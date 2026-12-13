// Host tests for actors_near_point's ordering: nearest first, ties kept in the order the tree is
// walked, and a full list keeping only the nearest.
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>

#include "fakes/fake_memory.hpp"
#include "game/actors.hpp"
#include "game/builds.hpp"
#include "game/env.hpp"
#include "game/offsets.hpp"

using namespace gz;
using namespace gz::game;

namespace {

constexpr uptr kMain = 0x10000000;
constexpr uptr kMgr = 0x20000000;
constexpr uptr kEntries = 0x21000000;  // 0x40 bytes each
constexpr uptr kActors = 0x22000000;   // 0x1000 bytes each
constexpr uptr kStrings = 0x23000000;

const auto& build = kBuilds[1];

uptr entry_at(int i) { return kEntries + static_cast<uptr>(i) * 0x40u; }
uptr actor_at(int i) { return kActors + static_cast<uptr>(i) * 0x1000u; }

// Actors 0..n-1 at x = xs[i], all in one same-key chain (walked in index order), running.
template <usize N>
void make_chain(test::FakeMemory& mem, const std::array<f32, N>& xs) {
  for (usize i = 0; i < N; ++i) {
    const uptr a = actor_at(static_cast<int>(i));
    const uptr str = kStrings + i * 0x40u;
    std::array<u8, 64> raw{};
    std::memcpy(raw.data(), "Obj_Pot", 7);
    raw[7] = static_cast<u8>('A' + i);
    assert(mem.write_bytes(str, raw).has_value());
    assert(mem.write<uptr>(a + 0x20, str).has_value());
    assert(mem.write<u32>(a + 0x2C, 4u).has_value());
    assert(mem.write<Vec3>(a + off::kActorPos, Vec3{xs[i], 0.0f, 0.0f}).has_value());
    assert(mem.write<uptr>(entry_at(static_cast<int>(i)) + 0x28, a).has_value());
    if (i > 0)
      assert(mem.write<uptr>(entry_at(static_cast<int>(i) - 1) + 0x38, entry_at(static_cast<int>(i)))
                 .has_value());
  }
  assert(mem.write<uptr>(kMgr + 0x38, entry_at(0) + 8).has_value());
}

void setup(test::FakeMemory& mem) {
  mem.add_region(kMain + build.actor_mgr_ptr, 8);
  mem.add_region(kMgr, 0x100);
  mem.add_region(kEntries, 0x40 * 16);
  mem.add_region(kActors, 0x1000 * 16);
  mem.add_region(kStrings, 0x40 * 16);
  assert(mem.write<uptr>(kMain + build.actor_mgr_ptr, kMgr).has_value());
}

template <usize M>
void expect(const std::array<ActorNear, M>& out, usize n, std::initializer_list<int> want) {
  assert(n == want.size());
  usize i = 0;
  for (const int w : want)
    assert(out[i++].ptr == actor_at(w));
}

void test_order_and_full_list() {
  test::FakeMemory mem;
  setup(mem);
  // Distances from the origin: 5, 2, 8, 2, 1, 9, 3.
  make_chain(mem, std::array<f32, 7>{5.0f, 2.0f, 8.0f, -2.0f, 1.0f, 9.0f, 3.0f});
  set_active_env({&mem, kMain, &build});

  // Room for all: nearest first, the two at 2 in walk order.
  std::array<ActorNear, 8> all{};
  expect(all, actors_near_point({}, 100.0f, all), {4, 1, 3, 6, 0, 2, 5});

  // Room for 3: only the 3 nearest stay.
  std::array<ActorNear, 3> three{};
  expect(three, actors_near_point({}, 100.0f, three), {4, 1, 3});

  // Room for 1.
  std::array<ActorNear, 1> one{};
  expect(one, actors_near_point({}, 100.0f, one), {4});

  // The radius leaves out the far ones (a distance equal to it is in).
  std::array<ActorNear, 8> near{};
  expect(near, actors_near_point({}, 3.0f, near), {4, 1, 3, 6});

  // Room for 2 with a tie at the edge: the first of the equal ones walked stays.
  std::array<ActorNear, 2> two{};
  expect(two, actors_near_point({}, 100.0f, two), {4, 1});

  // Another point: distances 4, 1, 7, 3, 0, 8, 2.
  std::array<ActorNear, 4> four{};
  expect(four, actors_near_point({1.0f, 0.0f, 0.0f}, 100.0f, four), {4, 1, 6, 3});
  set_active_env({});
}

void test_names_kept() {
  test::FakeMemory mem;
  setup(mem);
  make_chain(mem, std::array<f32, 3>{3.0f, 1.0f, 2.0f});
  set_active_env({&mem, kMain, &build});
  std::array<ActorNear, 2> two{};
  assert(actors_near_point({}, 100.0f, two) == 2);
  assert(two[0].name.view() == "Obj_PotB" && two[1].name.view() == "Obj_PotC");
  assert(two[0].distance == 1.0f && two[1].distance == 2.0f);
  set_active_env({});
}

}  // namespace

int main() {
  test_order_and_full_list();
  test_names_kept();
  std::printf("test_game_actors_near: all checks passed\n");
  return 0;
}
