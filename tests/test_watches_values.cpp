// Host test for the watches' values as text and what a lock keeps: Link's x/y/z in each display type
// (negative zero and a NaN's bits too), memory floats, the facing lock's captured bits, and a
// watch_list or a watches mask holding more watches than there are.
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>

#include "app/settings.hpp"
#include "fakes/fake_fs.hpp"
#include "fakes/fake_memory.hpp"
#include "features/views/watches.hpp"
#include "game/builds.hpp"
#include "game/env.hpp"

using namespace gz;
using namespace gz::features;
using W = BuiltinWatch;

namespace {

constexpr uptr kMain = 0x10000000;
constexpr uptr kHeap = 0x30000000;
constexpr uptr kDispHop = kHeap, kDisp = kHeap + 0x1000, kHolder = kHeap + 0x2000, kActor = kHeap + 0x4000;
constexpr uptr kMemWatch = kHeap + 0x8000;
const auto& build = game::kBuilds[1];

// Guest memory with Link: drawn at disp + 0x29C, his actor (facing cos at +0x328, sin at +0x330).
struct World {
  test::FakeMemory mem;
  World() {
    mem.add_region(kHeap, 0x10000);
    mem.add_region(kMain + build.disp_ptr, 8);
    const auto& lp = build.link_paths[0];
    mem.add_region(kMain + lp.global, 8);
    w<uptr>(kMain + build.disp_ptr, kDispHop);
    w<uptr>(kDispHop, kDisp);
    w<uptr>(kMain + lp.global, kHolder);
    w<uptr>(kHolder + lp.member, kActor);
    w<uptr>(kActor, kMain + build.vt_linkobj);
    game::set_active_env({&mem, kMain, &build});
  }
  ~World() { game::set_active_env({}); }
  template <typename T>
  void w(uptr addr, const T& v) {
    assert(mem.write<T>(addr, v).has_value());
  }
  void link_at(Vec3 p) { w<Vec3>(kDisp + 0x29C, p); }
};

std::string text_of(W which) {
  std::array<char, 64> buf{};
  StringSink out(buf);
  watches_feature().watch_text(which, out);
  return std::string(out.view());
}

std::string entry_text(usize i) {
  std::array<char, 64> buf{};
  StringSink out(buf);
  watches_feature().entry_text(*watches_feature().entry(i), out);
  return std::string(out.view());
}

void test_float_types() {
  World wd;
  auto& w = watches_feature();
  struct Case {
    f32 v;
    const char *f32_text, *s32_text, *x32_text;
  };
  const f32 nan = std::bit_cast<f32>(0x7FC00001u);
  constexpr std::array<Case, 9> kCases = {{
      {0.0f, "0.00", "0", "0x00000000"},
      {-0.0f, "-0.00", "0", "0x80000000"},
      {1.5f, "1.50", "2", "0x3fc00000"},
      {-1.5f, "-1.50", "-2", "0xbfc00000"},
      {2.4999f, "2.50", "2", "0x401ffe5d"},
      {-2.5f, "-2.50", "-3", "0xc0200000"},
      {1234.567f, "1234.57", "1235", "0x449a5225"},
      {-0.004f, "-0.00", "0", "0xbb83126f"},
      {16777216.0f, "16777216.00", "16777216", "0x4b800000"},
  }};
  for (const Case& c : kCases) {
    for (usize axis = 0; axis < 3; ++axis) {
      Vec3 p{7.0f, 8.0f, 9.0f};
      (axis == 0 ? p.x : axis == 1 ? p.y : p.z) = c.v;
      wd.link_at(p);
      const W which = static_cast<W>(axis);
      w.set_type(static_cast<i32>(which), 0);
      assert(text_of(which) == c.f32_text);
      w.set_type(static_cast<i32>(which), 1);
      assert(text_of(which) == c.s32_text);
      w.set_type(static_cast<i32>(which), 2);
      assert(text_of(which) == c.x32_text);
    }
  }
  wd.link_at({nan, -nan, std::numeric_limits<f32>::infinity()});
  w.set_type(static_cast<i32>(W::X), 2);
  w.set_type(static_cast<i32>(W::Y), 2);
  w.set_type(static_cast<i32>(W::Z), 2);
  assert(text_of(W::X) == "0x7fc00001");
  assert(text_of(W::Y) == "0xffc00001");
  assert(text_of(W::Z) == "0x7f800000");
  for (const W which : {W::X, W::Y, W::Z})
    w.set_type(static_cast<i32>(which), 0);
}

void test_memory_floats() {
  World wd;
  auto& w = watches_feature();
  w.set_list({});
  assert(w.add_memory(kMemWatch, WatchType::F32));
  const usize i = w.count() - 1;
  struct Case {
    u32 bits;
    const char* text;
  };
  constexpr std::array<Case, 6> kCases = {{
      {0x00000000u, "0"},
      {0x80000000u, "-0"},
      {0x3DCCCCCDu, "0.1"},
      {0xC2F6E979u, "-123.456"},
      {0x7F800000u, "inf"},
      {0xFF800000u, "-inf"},
  }};
  for (const Case& c : kCases) {
    wd.w<u32>(kMemWatch, c.bits);
    assert(entry_text(i) == c.text);
  }
  w.set_list({});
}

// The facing lock keeps atan2(sin, cos) as an f32's bits, nothing over them.
void test_facing_lock() {
  World wd;
  auto& w = watches_feature();
  w.set_list({});
  assert(w.add(W::Facing));
  usize i = 0;
  while (w.entry(i)->id != static_cast<i16>(W::Facing))
    ++i;
  constexpr std::array<std::array<f32, 2>, 5> kFacing = {{
      {0.6f, -0.8f}, {-0.0f, 1.0f}, {0.0f, -1.0f}, {-1.0f, -0.0f}, {0.70710677f, 0.70710677f}}};
  for (const auto& [fx, fz] : kFacing) {
    wd.w<f32>(kActor + 0x328, fz);
    wd.w<f32>(kActor + 0x330, fx);
    assert(w.toggle_lock(i) && w.entry(i)->locked && w.entry(i)->locked_size == 0);
    assert(w.entry(i)->locked_value == std::bit_cast<u32>(std::atan2(fx, fz)));
    assert(w.toggle_lock(i) && !w.entry(i)->locked);
  }
  w.set_list({});
}

void load(test::FakeFileSystem& fs, const std::string& text) {
  assert(fs.write_file(app::kSettingsPath,
                       std::span<const u8>(reinterpret_cast<const u8*>(text.data()), text.size()))
             .has_value());
  assert(app::load_settings(fs).has_value());
}

void test_long_lists() {
  auto& w = watches_feature();
  test::FakeFileSystem fs;
  (void)fs.mount();
  // 29 entries are read, the 30th not: Facing stays out and keeps its type.
  w.set_type(static_cast<i32>(W::Facing), 0);
  std::string list = "watch_list=";
  for (int k = 0; k < 29; ++k)
    list += k % 2 ? "5:0:0," : "0:1:1,";
  list += "3:2:1\n";
  load(fs, list);
  assert(w.count() == 3 && w.entry(0)->id == static_cast<i16>(W::X) && w.entry(0)->hidden);
  assert(w.entry(1)->id == static_cast<i16>(W::Speed) && !w.entry(1)->hidden);
  assert(w.entry(2)->id == static_cast<i16>(W::JsHeight));
  assert(!w.has(W::Facing) && w.builtin_type(static_cast<i32>(W::Facing)) == 0);
  assert(w.builtin_type(static_cast<i32>(W::X)) == 1);
  // every bit of the old mask: the built-in watches in id order, the actor-bound ones left out
  load(fs, "watches=2147483647\n");
  assert(w.count() == 21);
  for (usize k = 0; k < 21; ++k)
    assert(w.entry(k)->id == static_cast<i16>(k));
  w.set_list({});
}

}  // namespace

int main() {
  test_float_types();
  test_memory_floats();
  test_facing_lock();
  test_long_lists();
  std::puts("test_watches_values: ok");
  return 0;
}
