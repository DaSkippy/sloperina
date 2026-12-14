#include <cassert>
#include <cstdio>
#include <cstring>

#include "core/string.hpp"
#include "fakes/fake_memory.hpp"
#include "game/builds.hpp"
#include "game/env.hpp"
#include "game/safety_mgr.hpp"

using namespace gz;
using namespace gz::game;

namespace {

// MurmurHash3_x86_32 with seed 0, written out here so the table's hashes are checked independently.
u32 murmur3(std::string_view text) {
  const usize len = text.size();
  u32 h = 0;
  for (usize i = 0; i + 4 <= len; i += 4) {
    u32 k;
    std::memcpy(&k, text.data() + i, 4);
    k *= 0xCC9E2D51u, k = k << 15 | k >> 17, k *= 0x1B873593u;
    h ^= k, h = h << 13 | h >> 19, h = h * 5 + 0xE6546B64u;
  }
  u32 k = 0;
  for (usize i = len & 3; i > 0; i--)
    k = k << 8 | static_cast<u8>(text[(len & ~usize{3}) + i - 1]);
  if (len & 3) {
    k *= 0xCC9E2D51u, k = k << 15 | k >> 17, k *= 0x1B873593u;
    h ^= k;
  }
  h ^= static_cast<u32>(len);
  h ^= h >> 16, h *= 0x85EBCA6Bu, h ^= h >> 13, h *= 0xC2B2AE35u, h ^= h >> 16;
  return h;
}

void test_names() {
  static constexpr std::string_view kNames[] = {
      "Common_DisableWarp", "Common_ShutterEnemy", "Default", "Defeat_Ganon", "Defeat_Ganon_InBattle",
      "DoorOfTime", "Get_Epona", "Get_StoneOfFire", "Get_StoneOfForest", "Get_StoneOfWater",
      "Get_StoneOfWater_MiddleBoss", "Market_Item_Bottle_TutorialEvent", "MiniGame", "MiniGame_PossibleWarp",
      "MiniGame_PossibleWarp_DiggingHole", "MiniGame_TimeStop", "SageOfFire", "SageOfForest",
      "SageOfForest_Step06", "SageOfShadow", "SageOfShadow_BattleOnShip", "SageOfShadow_BeforeBossRoom",
      "SageOfSpirit", "SageOfWater", "SageOfWater_MiddleBoss", "SubEvent_AllBossBattle",
      "SubEvent_GetStormSong", "SubEvent_GetStormSong_BeforeBossRoom",
  };
  static_assert(std::size(kNames) == 28);
  assert(murmur3("MiniGame_TimeStop") == 0xFAE899F0u && murmur3("MiniGame") == 0x3408E01Bu);
  for (const auto name : kNames) {
    const auto found = safety_setting_name(murmur3(name));
    assert(found == name);       // each hash in the table is its name's
    assert(found.size() <= 40);  // fits a watch's value
  }
  assert(safety_setting_name(0).empty() && safety_setting_name(0xFAE899F1u).empty());
  std::puts("PASS: all 28 setting names by MurmurHash3, unknown hashes");
}

std::string_view flags_text(u16 raw, std::span<char> buf) {
  StringSink sink(buf);
  safety_flags_text(SafetyFlags(raw), sink);
  return cstr_view(buf.data(), buf.size());
}

void test_flag_words() {
  char text[96];
  assert(flags_text(0x14C8, text) == "on save warp grab time");  // MiniGame_TimeStop, read in game
  assert(flags_text(0, text) == "0");
  assert(flags_text(0x8001, text) == "mini err");  // Minigame | NoTempSaveError
  assert(flags_text(0xFFFF, text) == "mini on area save warp place box grab boot time end pause err +0x16");
  assert(flags_text(0x0004, text) == "+0x4");
  char small[8];
  std::memset(small, 'x', sizeof(small));
  assert(flags_text(0xFFFF, std::span(small, 6)) == "mini ");  // cut, terminated, nothing past the end
  assert(small[6] == 'x' && small[7] == 'x');
  std::puts("PASS: flag words, unknown bits, none, truncation");
}

// One block stands for everything mapped: "main" (a slot and the vtables) and the heap's objects.
constexpr uptr kBase = 0x10000000;
constexpr usize kMemSize = 0x8000;
constexpr u32 kSceneMgrSlot = 0x100;  // main+: the scene manager's pointer
constexpr uptr kSceneMgr = kBase + 0x3000;
constexpr uptr kScenes = kBase + 0x1000;  // each World's two scenes, 0x100 each
constexpr uptr kComponents = kBase + 0x3800;  // 64 pointers
constexpr uptr kObjects = kBase + 0x4000;     // a component each 0x80
constexpr usize kObjectSize = 0x80;
constexpr u32 kVtSafety = 0x6000;  // main+: GameSafetyMgr's vtable
constexpr u32 kVtOther = 0x6200;
constexpr u32 kVtPlain = 0x6400;

constexpr uptr object(u32 i) { return kObjects + i * kObjectSize; }

// The manager found is kept while the current scene stays (looked for again only when it is gone),
// so each World's scenes are at addresses no other World used.
struct World {
  test::FakeMemory mem;
  BuildOffsets build = kBuilds[1];
  inline static u32 made = 0;
  uptr scene_a = kScenes + made * 0x200;
  uptr scene_b = scene_a + 0x100;

  World() {
    assert(scene_b + 0x100 <= kSceneMgr);
    ++made;
    mem.add_region(kBase, kMemSize);
    build.scene_mgr_ptr = ReqOff(kSceneMgrSlot);
    build.vt_safety_mgr = ReqOff(kVtSafety);
    put64(kBase + kSceneMgrSlot, kSceneMgr);
  }
  void put32(uptr addr, u32 v) { assert(mem.write<u32>(addr, v).has_value()); }
  void put64(uptr addr, u64 v) { assert(mem.write<u64>(addr, v).has_value()); }

  // A scene of `count` components, all plain but for GameSafetyMgr at `entry` (-1: none); entry 3 is
  // empty, as the game's scenes have.
  uptr put_scene(uptr scene, u32 count, int entry) {
    for (u32 i = 0; i < 64; ++i)
      put64(kComponents + i * 8, 0);
    for (u32 i = 0; i < count && i < 64; ++i) {
      for (usize b = 0; b < kObjectSize; b += 8)
        put64(object(i) + b, 0);
      const u32 vt = static_cast<int>(i) == entry ? kVtSafety : (i % 2 ? kVtOther : kVtPlain);
      put64(object(i), kBase + vt);
      if (i != 3)
        put64(kComponents + i * 8, object(i));
    }
    put32(scene + 0x50, count);
    put64(scene + 0x58, kComponents);
    put64(kSceneMgr + 0x1F0, scene);
    return entry >= 0 ? object(static_cast<u32>(entry)) : 0;
  }

  std::optional<SafetyState> state() { return read_safety_state(mem, kBase, build); }
};

void test_find() {
  World w;
  uptr mgr = w.put_scene(w.scene_a, 41, 28);
  w.put32(mgr + 0x50, 0xBEEF14C8u);  // only the low 16 bits are the flags
  w.put32(mgr + 0x54, 0xFAE899F0u);
  auto st = w.state();
  assert(st && st->manager == mgr && st->flags.raw() == 0x14C8 && st->name_hash == 0xFAE899F0u);
  set_active_env({&w.mem, kBase, &w.build});
  auto addrs = safety_addresses();
  assert(addrs && addrs->flags_addr == mgr + 0x50 && addrs->name_hash_addr == mgr + 0x54);
  set_active_env({});

  w.mem.reads = 0;
  st = w.state();
  assert(st && st->flags.raw() == 0x14C8);
  assert(w.mem.reads <= 6);  // the manager kept: the scene, its vtable, the two values

  w.put32(mgr + 0x50, 0x0048), w.put32(mgr + 0x54, 0x3408E01Bu);  // a live change shows at once
  st = w.state();
  assert(st && st->flags.raw() == 0x0048 && st->name_hash == 0x3408E01Bu);

  // another scene, the manager at another entry
  mgr = w.put_scene(w.scene_b, 20, 5);
  w.put32(mgr + 0x50, 0x0008), w.put32(mgr + 0x54, 0x48DB8265u);
  st = w.state();
  assert(st && st->manager == mgr && st->flags.raw() == 0x0008 && st->name_hash == 0x48DB8265u);
  assert(safety_setting_name(st->name_hash) == "Default");

  // the same scene, the manager replaced by something else: not read stale
  w.put64(mgr, kBase + kVtPlain);
  assert(!w.state());
  std::puts("PASS: found at entry 28 and elsewhere, low 16 bits, live changes, scene change, replaced");
}

void test_absent() {
  {
    World w;
    w.put_scene(w.scene_a, 41, -1);
    assert(!w.state());
    assert(!w.state());
    const uptr mgr = w.put_scene(w.scene_a, 41, 30);  // it turns up later in the same scene
    w.put32(mgr + 0x50, 0x0080), w.put32(mgr + 0x54, 0xEDB12E71u);
    std::optional<SafetyState> st;
    for (int call = 0; call < 40 && !st; ++call)
      st = w.state();
    assert(st && st->flags.raw() == 0x0080 && st->name_hash == 0xEDB12E71u);
  }
  {
    World w;
    w.put_scene(w.scene_b, 41, -1);
    w.put64(object(28), kBase + kVtOther);  // a different component at entry 28
    assert(!w.state());
  }
  {
    World w;
    w.put_scene(w.scene_a, 41, 28);
    w.put64(kSceneMgr + 0x1F0, 0);  // no current scene
    assert(!w.state());
  }
  {
    World w;
    w.put_scene(w.scene_a, 41, 28);
    w.put64(kBase + kSceneMgrSlot, 0);  // no scene manager
    assert(!w.state());
  }
  {
    World w;
    w.put_scene(w.scene_a, 65, 28);  // a count that can't be right
    assert(!w.state());
    w.put_scene(w.scene_b, 64, 28);  // the most there can be
    assert(w.state());
  }
  {
    World w;
    w.put_scene(w.scene_b, 41, 28);
    w.put64(w.scene_b + 0x58, 0xDEAD0000);  // the components aren't mapped
    assert(!w.state());
  }
  {
    World w;
    w.put_scene(w.scene_a, 41, 28);
    w.mem.add_hole(object(28), kObjectSize);  // the component isn't readable
    assert(!w.state());
  }
  {
    World w;
    const uptr mgr = w.put_scene(w.scene_a, 41, 28);
    w.put32(mgr + 0x50, 0x0008);
    w.mem.add_hole(mgr + 0x54, 4);  // the name hash isn't readable
    assert(!w.state());
  }
  std::puts("PASS: absent, found later, another component, null/unmapped/implausible chains");
}

}  // namespace

int main() {
  test_names();
  test_flag_words();
  test_find();
  test_absent();

  test::FakeMemory mem;
  const auto& build = kBuilds[1];  // 1.1.1
  const uptr kMain = 0x10000000;
  const uptr kSceneMgr = 0x20000000;
  const uptr kScene = 0x20008000;
  const uptr kCompArr = 0x20010000;
  const uptr kSafety = 0x20020000;

  // Missing regions -> clean nullopt.
  assert(!read_safety_state(mem, kMain, build).has_value());

  mem.add_region(kMain + build.scene_mgr_ptr, 0x100);
  mem.add_region(kSceneMgr, 0x240);
  mem.add_region(kScene, 0x100);
  mem.add_region(kCompArr, 0x400);
  mem.add_region(kSafety, 0x100);

  assert(mem.write<uptr>(kMain + build.scene_mgr_ptr, kSceneMgr).has_value());
  assert(mem.write<uptr>(kSceneMgr + 0x1F0, kScene).has_value());
  assert(mem.write<u32>(kScene + 0x50, 32u).has_value());
  assert(mem.write<uptr>(kScene + 0x58, kCompArr).has_value());
  assert(mem.write<uptr>(kCompArr + 28u * 8u, kSafety).has_value());
  assert(mem.write<uptr>(kSafety, kMain + build.vt_safety_mgr).has_value());
  const u16 raw_flags = static_cast<u16>(std::to_underlying(SafetyFlag::Active) |
                                         std::to_underlying(SafetyFlag::DisableSave) |
                                         std::to_underlying(SafetyFlag::DisableWarp));
  assert(mem.write<u32>(kSafety + 0x50, raw_flags).has_value());
  assert(mem.write<u32>(kSafety + 0x54, 0xFAE899F0u).has_value());  // MiniGame_TimeStop

  auto st = read_safety_state(mem, kMain, build);
  assert(st.has_value());
  assert(st->manager == kSafety);
  assert(st->name_hash == 0xFAE899F0u);
  assert(st->flags.has(SafetyFlag::Active));
  assert(st->flags.has(SafetyFlag::DisableSave));
  assert(st->flags.has(SafetyFlag::DisableWarp));
  assert(!st->flags.has(SafetyFlag::DisableTime));

  assert(safety_setting_name(st->name_hash) == "MiniGame_TimeStop");
  assert(safety_setting_name(0x12345678u).empty());

  FixedString<64> txt;
  auto sink = txt.sink();
  safety_flags_text(st->flags, sink);
  assert(txt.view() == "on save warp");

  txt.clear();
  auto sink2 = txt.sink();
  safety_flags_text(SafetyFlags{}, sink2);
  assert(txt.view() == "0");

  // Also test active_env() wrappers.
  set_active_env({&mem, kMain, &build});
  auto addrs = safety_addresses();
  assert(addrs.has_value());
  assert(addrs->flags_addr == kSafety + 0x50);
  assert(addrs->name_hash_addr == kSafety + 0x54);
  set_active_env({});

  std::printf("test_safety: all checks passed\n");
  return 0;
}
