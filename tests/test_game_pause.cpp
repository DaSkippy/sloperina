// Host tests for the pause manager's request counts: adding (kept at 0 or more, the flag bit kept),
// the combined masks, the freeze and the "pausetype" listing, against FakeMemory.
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>

#include "core/string.hpp"
#include "fakes/fake_memory.hpp"
#include "game/builds.hpp"
#include "game/env.hpp"
#include "game/pause_mgr.hpp"

using namespace gz;
using namespace gz::game;

namespace {

constexpr uptr kMain = 0x10000000;
constexpr uptr kMgr = 0x20000000;
constexpr uptr kTable = 0x20001000;
constexpr uptr kNames = 0x20002000;

const auto& build = kBuilds[1];

std::array<u32, 20> make_ids() {
  std::array<u32, 20> ids{};
  for (usize i = 0; i < 18; ++i)
    ids[i] = 0x01000000u + static_cast<u32>(i) * 0x0E000000u + 0x123u;
  ids[18] = kPauseGame;
  ids[19] = kPauseDebug;
  std::sort(ids.begin(), ids.end());
  for (usize i = 1; i < ids.size(); ++i)
    assert(ids[i - 1] < ids[i]);
  return ids;
}

uptr entry(usize i) { return kTable + i * 0x20u; }

usize index_of(const std::array<u32, 20>& ids, u32 id) {
  return static_cast<usize>(std::find(ids.begin(), ids.end(), id) - ids.begin());
}

void setup(test::FakeMemory& mem, const std::array<u32, 20>& ids) {
  mem.add_region(kMain + build.pause_mgr_ptr, 8);
  mem.add_region(kMgr, 0x40);
  mem.add_region(kTable, 20 * 0x20);
  mem.add_region(kNames, 20 * 0x40);
  assert(mem.write<uptr>(kMain + build.pause_mgr_ptr, kMgr).has_value());
  assert(mem.write<u64>(kMgr, 20u).has_value());
  assert(mem.write<uptr>(kMgr + 8, kTable).has_value());
  for (usize i = 0; i < 20; ++i) {
    assert(mem.write<u32>(entry(i) + 8, ids[i]).has_value());
    const uptr name = kNames + i * 0x40u;
    std::array<u8, 16> text{};
    if (ids[i] == kPauseGame)
      std::copy_n("GamePause", 9, text.begin());
    else if (ids[i] == kPauseDebug)
      std::copy_n("DebugPause", 10, text.begin());
    else if (i % 3 == 0)
      text[0] = 0;  // an empty name: "?"
    else {
      text[0] = 'P';
      text[1] = static_cast<u8>('a' + i);
    }
    assert(mem.write_bytes(name, text).has_value());
    if (i != 5)  // entry 5's name can't be read: "?"
      assert(mem.write<uptr>(entry(i), name).has_value());
    assert(mem.write<u32>(entry(i) + 0xC, 1u << i).has_value());
    assert(mem.write<u32>(entry(i) + 0x10, 0x100u << i).has_value());
    assert(mem.write<u32>(entry(i) + 0x14, 0xF0000000u >> i).has_value());
  }
}

u32 masks_word(test::FakeMemory& mem, u32 k) { return *mem.read<u32>(kMgr + 0x30 + k * 4u); }

void test_add_and_masks() {
  test::FakeMemory mem;
  const auto ids = make_ids();
  setup(mem, ids);
  set_active_env({&mem, kMain, &build});
  const usize g = index_of(ids, kPauseGame);

  assert(pause_count(kPauseGame) == 0);
  assert(pause_add(kPauseGame, 2));
  assert(pause_count(kPauseGame) == 2);
  assert(*mem.read<u32>(entry(g) + 0x1C) == 2u);
  assert(masks_word(mem, 0) == (1u << g));
  assert(masks_word(mem, 1) == (0x100u << g));
  assert(masks_word(mem, 2) == (0xF0000000u >> g));

  // Below 0: kept at 0; the flag bit stays.
  assert(mem.write<u32>(entry(g) + 0x1C, 0x80000001u).has_value());
  assert(pause_count(kPauseGame) == 1);
  assert(pause_add(kPauseGame, -5));
  assert(*mem.read<u32>(entry(g) + 0x1C) == 0x80000000u);
  assert(pause_count(kPauseGame) == 0);
  assert(masks_word(mem, 0) == 0 && masks_word(mem, 1) == 0 && masks_word(mem, 2) == 0);

  // Exactly to 0, then up from the flag alone.
  assert(pause_add(kPauseGame, 0));
  assert(*mem.read<u32>(entry(g) + 0x1C) == 0x80000000u);
  assert(pause_add(kPauseGame, 3));
  assert(*mem.read<u32>(entry(g) + 0x1C) == 0x80000003u);
  assert(pause_add(kPauseGame, -3));
  assert(*mem.read<u32>(entry(g) + 0x1C) == 0x80000000u);

  // Two entries counted: their masks or'd.
  assert(mem.write<u32>(entry(2) + 0x1C, 7u).has_value());
  assert(pause_add(kPauseGame, 1));
  assert(masks_word(mem, 0) == ((1u << g) | (1u << 2)));
  assert(masks_word(mem, 2) == ((0xF0000000u >> g) | (0xF0000000u >> 2)));

  // An id not in the table.
  assert(!pause_add(0x12345678u, 1));
  assert(!pause_count(0x12345678u).has_value());

  // Masks overridden, the previous ones given back.
  std::array<u32, 3> prev{};
  assert(pause_set_masks(kPauseGame, {0xAu, 0xBu, 0xCu}, &prev));
  assert(prev[0] == (1u << g) && prev[1] == (0x100u << g) && prev[2] == (0xF0000000u >> g));
  assert(masks_word(mem, 0) == (0xAu | (1u << 2)));
  set_active_env({});
}

void test_freeze() {
  test::FakeMemory mem;
  const auto ids = make_ids();
  setup(mem, ids);
  set_active_env({&mem, kMain, &build});
  const usize d = index_of(ids, kPauseDebug);
  assert(pause_freeze(true));
  assert(*mem.read<u32>(entry(d) + 0x1C) == 1u);
  assert(*mem.read<u32>(entry(d) + 0x14) == ((0xF0000000u >> d) | 0x2u));
  assert(masks_word(mem, 2) == ((0xF0000000u >> d) | 0x2u));
  assert(pause_freeze(true));  // already: nothing more
  assert(*mem.read<u32>(entry(d) + 0x1C) == 1u);
  assert(pause_freeze(false));
  assert(*mem.read<u32>(entry(d) + 0x1C) == 0u);
  assert(*mem.read<u32>(entry(d) + 0x14) == (0xF0000000u >> d));
  assert(masks_word(mem, 0) == 0);
  set_active_env({});
}

void test_list() {
  test::FakeMemory mem;
  const auto ids = make_ids();
  std::array<char, 4096> buf{};
  StringSink none(buf);
  set_active_env({&mem, kMain, &build});
  pause_list(none);
  assert(none.view() == "the pause manager isn't where this build's offset says\n");

  setup(mem, ids);
  assert(mem.write<u32>(entry(4) + 0x1C, 0x80000009u).has_value());
  StringSink out(buf);
  pause_list(out);
  // One line each, in table order.
  usize lines = 0;
  for (const char c : out.view())
    lines += c == '\n' ? 1u : 0u;
  assert(lines == 20);
  u64 hash = 0xCBF29CE484222325ull;
  for (const char c : out.view())
    hash = (hash ^ static_cast<u8>(c)) * 0x100000001B3ull;
  const std::string_view first = out.view().substr(0, out.view().find('\n'));
  assert(first == "? 0x1000123 masks 00000001 00000100 F0000000 count 0");
  assert(out.view().contains(" count 9\n"));             // the flag bit left out
  assert(out.view().contains("\n? 0x"));                 // an unreadable name
  assert(out.view().contains("\nGamePause 0x"));
  assert(hash == 0x42D2BCB7A85DEB34ull);                 // the whole listing
  set_active_env({});
}

void test_ids() {
  assert(pause_id("") == 0);
  assert(pause_id("GamePause") == kPauseGame);
  assert(pause_id("0x1F") == 0x1Fu);
  assert(pause_id("0XFFFFFFFF") == 0xFFFFFFFFu);
  assert(pause_id("0x100000000") == 0);
  assert(pause_id("0xZZ") == 0);
  assert(pause_id("0x") == murmur3("0x"));
}

}  // namespace

int main() {
  test_add_and_masks();
  test_freeze();
  test_list();
  test_ids();
  std::printf("test_game_pause: all checks passed\n");
  return 0;
}
