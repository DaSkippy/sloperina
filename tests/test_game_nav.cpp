// Host tests for finding a UI screen by name among the UI manager's screens (at most the first 256
// looked at), as the item wheel's phase reads it, against FakeMemory.
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>

#include "fakes/fake_memory.hpp"
#include "game/builds.hpp"
#include "game/env.hpp"
#include "game/nav_state.hpp"
#include "game/offsets.hpp"

using namespace gz;
using namespace gz::game;

namespace {

constexpr uptr kMain = 0x10000000;
constexpr uptr kHold = 0x30000000;
constexpr uptr kMgr = 0x30001000;
constexpr uptr kList = 0x30002000;
constexpr uptr kScreens = 0x30100000;  // 0x200 each
constexpr uptr kNames = 0x30200000;    // 0x40 each
constexpr usize kCount = 300;

const auto& build = kBuilds[1];

uptr screen_at(usize i) { return kScreens + i * 0x200u; }

void name_screen(test::FakeMemory& mem, usize i, const char* name) {
  std::array<u8, 0x40> raw{};
  std::memcpy(raw.data(), name, std::strlen(name));
  assert(mem.write_bytes(kNames + i * 0x40u, raw).has_value());
}

void setup(test::FakeMemory& mem) {
  mem.add_region(kMain + build.ui_mgr_ptr, 8);
  mem.add_region(kHold, 8);
  mem.add_region(kMgr, 0x40);
  mem.add_region(kList, kCount * 8);
  mem.add_region(kScreens, kCount * 0x200);
  mem.add_region(kNames, kCount * 0x40);
  assert(mem.write<uptr>(kMain + build.ui_mgr_ptr, kHold).has_value());
  assert(mem.write<uptr>(kHold, kMgr).has_value());
  assert(mem.write<u32>(kMgr + 0x08, static_cast<u32>(kCount)).has_value());
  assert(mem.write<uptr>(kMgr + 0x10, kList).has_value());
  for (usize i = 0; i < kCount; ++i) {
    assert(mem.write<uptr>(kList + i * 8u, screen_at(i)).has_value());
    assert(mem.write<uptr>(screen_at(i) + off::kUiScreenName, kNames + i * 0x40u).has_value());
    assert(mem.write<u32>(screen_at(i) + off::kUiScreenPhase, static_cast<u32>(i) << 16).has_value());
    name_screen(mem, i, "Other_00");
  }
}

void test_first_256() {
  test::FakeMemory mem;
  setup(mem);
  set_active_env({&mem, kMain, &build});

  // Past the first 256: not looked at.
  name_screen(mem, 256, "ShortCut_00");
  assert(wheel_phase() == -1);
  name_screen(mem, 256, "Other_00");

  // The last one looked at.
  name_screen(mem, 255, "ShortCut_00");
  assert(wheel_phase() == 255);
  // Kept while it still has the name.
  assert(mem.write<u32>(screen_at(255) + off::kUiScreenPhase, 2u << 16).has_value());
  assert(wheel_phase() == 2);

  // Gone from 255: found again, at 7.
  name_screen(mem, 255, "Other_00");
  name_screen(mem, 7, "ShortCut_00");
  assert(wheel_phase() == 7);

  // A count below 256 is the limit.
  name_screen(mem, 7, "Other_00");
  name_screen(mem, 20, "ShortCut_00");
  assert(mem.write<u32>(kMgr + 0x08, 20u).has_value());
  assert(wheel_phase() == -1);
  assert(mem.write<u32>(kMgr + 0x08, 21u).has_value());
  assert(wheel_phase() == 20);

  // A count of exactly 256, then none.
  name_screen(mem, 20, "Other_00");
  name_screen(mem, 255, "ShortCut_00");
  assert(mem.write<u32>(kMgr + 0x08, 256u).has_value());
  assert(wheel_phase() == 2);
  name_screen(mem, 255, "Other_00");
  name_screen(mem, 0, "ShortCut_00");
  assert(mem.write<u32>(kMgr + 0x08, 0u).has_value());
  assert(wheel_phase() == -1);
  // An enormous count reads only the first 256.
  assert(mem.write<u32>(kMgr + 0x08, 0xFFFFFFFFu).has_value());
  assert(wheel_phase() == 0);
  set_active_env({});
}

}  // namespace

int main() {
  test_first_256();
  std::printf("test_game_nav: all checks passed\n");
  return 0;
}
