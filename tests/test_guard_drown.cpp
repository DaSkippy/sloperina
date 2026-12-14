// Host tests for the guards' paths and the drown watches: the rails the layout gives an actor, and a
// dog's and a cucco's drowning counters frame by frame, against FakeMemory laid out as the game's
// 1.1.1 build keeps them.
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string_view>

#include "core/string.hpp"
#include "fakes/fake_memory.hpp"
#include "features/views/drownview.hpp"
#include "features/views/guardview.hpp"
#include "game/builds.hpp"
#include "game/env.hpp"
#include "game/offsets.hpp"

#include "game/generated/data.h"

using namespace gz;

namespace {

constexpr uptr kMain = 0x10000000;
constexpr uptr kHeap = 0x40000000;
constexpr usize kHeapSize = 4u << 20;
const auto& build = game::kBuilds[1];

struct Hash {
  u64 h = 0xcbf29ce484222325ull;
  void bytes(const void* p, usize n) {
    const auto* b = static_cast<const u8*>(p);
    for (usize i = 0; i < n; ++i)
      h = (h ^ b[i]) * 0x100000001b3ull;
  }
  void u(u64 v) { bytes(&v, 8); }
  // A float scaled and truncated to a whole number, negatives included (-1 means "none" here); a direct
  // float-to-unsigned cast of a negative is undefined and differs between aarch64 and x86-64.
  void scaled(f32 v, f32 scale) { u(static_cast<u64>(static_cast<i64>(v * scale))); }
  void s(std::string_view t) { bytes(t.data(), t.size()), u(0xFFu); }
};

struct World {
  test::FakeMemory mem;
  uptr next = kHeap;
  uptr mgr = 0;
  uptr last_entry = 0;

  World() {
    mem.add_region(kHeap, kHeapSize);
    for (const u32 off : {build.actor_mgr_ptr, build.frame_counter})
      mem.add_region(kMain + off, 8);
    mgr = alloc(0x100);
    w<uptr>(kMain + build.actor_mgr_ptr, mgr);
  }
  uptr alloc(usize size) {
    const uptr p = next;
    next += (size + 15) & ~static_cast<usize>(15);
    assert(next <= kHeap + kHeapSize);
    return p;
  }
  template <typename T>
  void w(uptr addr, const T& v) {
    assert(mem.write<T>(addr, v).has_value());
  }
  uptr str(std::string_view s) {
    const uptr p = alloc(s.size() + 16);
    assert(mem.write_bytes(p, {reinterpret_cast<const u8*>(s.data()), s.size()}).has_value());
    return p;
  }
  uptr actor(std::string_view name, Vec3 pos) {
    const uptr a = alloc(0x1000);
    w<uptr>(a + 0x20, str(name));
    w<u32>(a + 0x2C, 4);
    w<Vec3>(a + game::off::kActorPos, pos);
    const uptr e = alloc(0x40);
    w<uptr>(e + 0x28, a);
    if (last_entry)
      w<uptr>(last_entry + 0x38, e);
    else
      w<uptr>(mgr + 0x38, e + 8);
    last_entry = e;
    return a;
  }
};

// --- the rails the layout links to an actor -----------------------------------------------------

void test_rails() {
  World wd;
  const uptr npc = wd.actor("Npc_Walker", {0.0f, 0.0f, 0.0f});
  const uptr pre = wd.alloc(0x100);
  wd.w<uptr>(npc + 0x3D8, pre);
  game::set_active_env({&wd.mem, kMain, &build});
  auto& gv = features::guardview_feature();
  const auto owners = game::data::rail_owners();
  assert(!owners.empty());
  const auto count = [&](u64 id) {
    usize n = 0;
    for (const auto& o : owners)
      n += o.instance == id;
    return n;
  };
  usize checked = 0, most = 0;
  for (const auto& o : owners) {
    for (const u64 id : {o.instance, o.instance - 1, o.instance + 1}) {
      wd.w<u64>(pre + 0x88, id);
      const usize want = id == 0 || id == ~0ull || id == 0xFFFFFFFFull ? 0 : count(id);
      assert(gv.rails_of(npc) == want);
      assert(gv.has_path(npc) == (want > 0));
      most = want > most ? want : most;
      ++checked;
    }
  }
  for (const u64 id : std::initializer_list<u64>{0ull, 1ull, ~0ull, 0xFFFFFFFFull, owners.front().instance - 1,
                                                owners.back().instance + 1}) {
    wd.w<u64>(pre + 0x88, id);
    assert(gv.rails_of(npc) == count(id));
  }
  assert(gv.rails_of(0) == 0);
  std::printf("rails: %zu owners, %zu ids checked, at most %zu rails one actor's\n", owners.size(), checked, most);
  game::set_active_env({});
}

// --- drowning ------------------------------------------------------------------------------------

struct Drowner {
  uptr actor = 0;
  uptr unit = 0;
  std::array<uptr, 16> nodes{};
};

// An actor whose action controller loaded `module` (after another one), and the counter nodes made
// after its unit: (index, frame counter) each.
Drowner drowner(World& wd, std::string_view name, std::string_view module,
                std::initializer_list<std::pair<u16, bool>> counters) {
  Drowner d;
  d.actor = wd.actor(name, {1.0f, 2.0f, 3.0f});
  wd.w<Vec3>(d.actor + 0x2EC, Vec3{4.5f, -1.25f, 7.0f});
  const uptr comps = wd.alloc(0x400), bsa = wd.alloc(0x200), holder = wd.alloc(0x100), ctrl = wd.alloc(0x200);
  wd.w<uptr>(d.actor + 0x270, comps);
  wd.w<uptr>(comps + 0x188, bsa);
  wd.w<uptr>(bsa + 0x1B0, holder);
  wd.w<uptr>(holder + 0x80, ctrl);
  wd.w<uptr>(ctrl + 0x1F0, d.actor);
  const auto def = [&](std::string_view file_name) {
    const uptr df = wd.alloc(0x20), file = wd.alloc(0x200);
    wd.w<uptr>(df + 0x10, file);
    wd.w<u32>(file, 0x20424941u);
    wd.w<u32>(file + 0x24, 0x80);
    assert(wd.mem.write_bytes(file + 0x80, {reinterpret_cast<const u8*>(file_name.data()), file_name.size()})
               .has_value());
    return df;
  };
  const uptr other = def("Kokko.action.peck.module"), mine = def(module);
  const uptr defs = wd.alloc(0x10);
  wd.w<uptr>(defs, other), wd.w<uptr>(defs + 8, mine);
  wd.w<u32>(ctrl + 0x168, 2), wd.w<uptr>(ctrl + 0x170, defs);
  const uptr u_other = wd.alloc(0x40);
  d.unit = wd.alloc(0x8000);
  wd.w<uptr>(u_other + 0x10, other);
  wd.w<uptr>(d.unit + 0x10, mine);
  const uptr units = wd.alloc(0x30);
  wd.w<uptr>(units, u_other), wd.w<uptr>(units + 0x18, d.unit);
  wd.w<u32>(ctrl + 0x18, 2), wd.w<uptr>(ctrl + 0x20, units);
  usize k = 0;
  for (const auto& [index, frames] : counters) {
    const uptr node = d.unit + 0x100 + 0x80 * k;
    wd.w<uptr>(node, kMain + (frames ? build.vt_frame_counter_node : build.vt_generic_counter_node));
    wd.w<uptr>(node + 8, d.unit);
    wd.w<u16>(node + 0x1C, index);
    if (frames) {
      const uptr len = wd.alloc(0x10);
      wd.w<f32>(len, 600.0f);
      wd.w<uptr>(node + 0x50, len | 1u);
    } else {
      wd.w<f32>(node + 0x2C, 60.0f);
    }
    d.nodes[k++] = node;
  }
  return d;
}

void say(Hash& h, features::DrownViewFeature& dv, std::string_view when) {
  FixedString<256> line;
  auto out = line.sink();
  for (const auto which : {features::kDwState, features::kDwDrown, features::kDwFade, features::kDwRespawn}) {
    dv.text(which, out);
    out.push_back('|');
  }
  uptr addr = 0;
  bool is_f32 = false;
  const bool has = dv.address(addr, is_f32);
  out.cat(has ? 1 : 0, ' ', Hex{addr & 0xFFFFF, 0, false}, ' ', is_f32 ? 1 : 0);
  h.s(line.view());
  h.s(when);
}

void test_drown() {
  World wd;
  // 14 counters: the first twelve are kept.
  const Drowner dog = drowner(wd, "Animal_Dog_A", "Animal_Dog.action.InterruptDrown.module",
                              {{99, false}, {3, false}, {7, true}, {8, false}, {9, false}, {10, false},
                               {11, false}, {12, false}, {13, false}, {14, false}, {15, false}, {16, false},
                               {3, false}, {3, false}});
  const Drowner cucco = drowner(wd, "Obj_Kokko", "Kokko.action.interruptdrown.module",
                                {{35, false}, {77, true}, {119, false}, {14, false}, {18, false}});
  const uptr none = wd.actor("Obj_Pot", {0.0f, 0.0f, 0.0f});
  game::set_active_env({&wd.mem, kMain, &build});
  auto& dv = features::drownview_feature();
  dv.on_init();
  assert(dv.kind(dog.actor) == features::kDrownDog);
  assert(dv.kind(cucco.actor) == features::kDrownCucco);
  assert(dv.kind(none) == features::kDrownNone);
  Hash h;
  u32 frame = 0;
  const auto step = [&]() {
    wd.w<u32>(kMain + build.frame_counter, ++frame);
    dv.on_frame(false);
  };

  static std::array<char, 2048> reply{};
  StringSink out(reply);
  assert(dv.remote_drown("Animal_Dog_A", out));
  h.s(out.view());
  assert(out.view() == "drown: Animal_Dog_A 0x40000100 (dog): idle, drown -, fade -, respawn -; back at home 4.50 "
                       "-1.25 7.00\n");
  say(h, dv, "watched");
  // The sink counter runs down from 60; one frame it stands still, then runs on.
  for (int f = 0; f < 9; ++f) {
    if (f != 4)
      wd.w<f32>(dog.nodes[1] + 0x20, 60.0f - static_cast<f32>(f));
    step();
    say(h, dv, "dog");
  }
  assert(dv.lock_set(true));
  wd.w<f32>(dog.nodes[1] + 0x20, 20.0f);
  step();
  say(h, dv, "locked");
  h.scaled(wd.mem.read<f32>(dog.nodes[1] + 0x20).value_or(-1.0f), 100.0f);
  assert(dv.lock_set(false));
  wd.w<f32>(dog.nodes[1] + 0x20, 19.0f);
  step();
  say(h, dv, "unlocked");
  // Gone still: the jump counter (14th node) isn't one of the twelve.
  for (int f = 0; f < 6; ++f) {
    step();
    say(h, dv, "still");
  }

  out.clear();
  assert(dv.remote_drown("Obj_Kokko show", out));
  h.s(out.view());
  assert(dv.own(cucco.actor) && dv.active() && !dv.own(dog.actor) && !dv.own(0));
  // In the water, then jumps (a frame counter counting up) every fourth frame, then sinks.
  f32 jump = 0.0f, water = 30.0f, sink = 60.0f;
  for (int f = 0; f < 34; ++f) {
    if (f < 4)
      wd.w<f32>(cucco.nodes[0] + 0x20, water -= 1.0f);
    else if (f < 26 && f % 4 == 1)
      wd.w<f32>(cucco.nodes[1] + 0x20, jump += 1.0f);
    else if (f >= 28)
      wd.w<f32>(cucco.nodes[3] + 0x20, sink -= 1.0f);
    step();
    say(h, dv, "cucco");
    h.scaled(dv.cucco_respawn_in(cucco.actor), 1000.0f);
  }
  Vec3 p{};
  h.u(dv.respawn_point(p)), h.scaled(p.x, 100.0f);
  out.clear();
  assert(dv.remote_aidump("Obj_Kokko", out));
  h.s(out.view());
  dv.toggle(cucco.actor);
  assert(!dv.own(cucco.actor) && !dv.active());
  dv.toggle(dog.actor);
  assert(dv.own(dog.actor) && dv.active());
  dv.toggle(dog.actor);
  assert(!dv.active());
  dv.watch(0);
  std::printf("drown hash %#llx\n", static_cast<unsigned long long>(h.h));
  assert(h.h == 0x4f84928f9c5efae6ull);
  game::set_active_env({});
}

}  // namespace

int main() {
  test_rails();
  test_drown();
  std::puts("test_guard_drown: ok");
  return 0;
}
