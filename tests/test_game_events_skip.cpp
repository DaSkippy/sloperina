// Host tests for the event skip: every flow's timeline player asked, the best result among them,
// and the end of an event with no timeline playing, against FakeMemory.
#include <array>
#include <cassert>
#include <cstdio>
#include <initializer_list>

#include "fakes/fake_memory.hpp"
#include "game/builds.hpp"
#include "game/env.hpp"
#include "game/events.hpp"
#include "game/offsets.hpp"

using namespace gz;
using namespace gz::game;

namespace {

constexpr uptr kMain = 0x10000000;
constexpr uptr kHold = 0x30000000;
constexpr uptr kMgr = 0x30001000;
constexpr uptr kEv = 0x30002000;
constexpr uptr kFlows = 0x30004000;
constexpr uptr kFlow0 = 0x30010000;    // 0x400 each
constexpr uptr kPlayer0 = 0x30020000;  // 0x100 each
constexpr uptr kVtAccept = 0x30030000;
constexpr uptr kVtRefuse = 0x30030100;

const auto& build = kBuilds[1];
test::FakeMemory* g_mem = nullptr;
int g_calls = 0;

void accept_skip(uptr player) {
  ++g_calls;
  const u32 r = *g_mem->read<u32>(player + 0x28);
  assert(g_mem->write<u32>(player + 0x28, r | 0x20u).has_value());
}

void refuse_skip(uptr) { ++g_calls; }

enum class Kind { Null, NoPlayer, Still, Accept, Refuse };

uptr flow_at(usize i) { return kFlow0 + i * 0x400u; }
uptr player_at(usize i) { return kPlayer0 + i * 0x100u; }

void make_event(test::FakeMemory& mem, std::initializer_list<Kind> kinds, u32 cur = 0) {
  assert(mem.write<uptr>(kMgr + 0x68, kEv).has_value());
  assert(mem.write<uptr>(kEv + off::kEventFlows, kFlows).has_value());
  assert(mem.write<i32>(kEv + off::kEventFlows - 8, static_cast<i32>(kinds.size())).has_value());
  assert(mem.write<u32>(kEv + off::kEventFlows + 0x60, cur).has_value());
  usize i = 0;
  for (const Kind k : kinds) {
    const uptr f = flow_at(i), p = player_at(i);
    assert(mem.write<uptr>(kFlows + i * 8u, k == Kind::Null ? 0 : f).has_value());
    assert(mem.write<u64>(f + 0x3B8, (k == Kind::Accept || k == Kind::Refuse) ? (1ull << 25) | 3u : 3u)
               .has_value());
    assert(mem.write<uptr>(f + 0x220, k == Kind::NoPlayer ? 0 : p).has_value());
    assert(mem.write<uptr>(p, k == Kind::Refuse ? kVtRefuse : kVtAccept).has_value());
    assert(mem.write<u32>(p + 0x2C, 1u).has_value());
    assert(mem.write<u32>(p + 0x28, 0u).has_value());
    ++i;
  }
}

void setup(test::FakeMemory& mem) {
  mem.add_region(kMain + build.event_mgr_ptr, 8);
  mem.add_region(kHold, 8);
  mem.add_region(kMgr, 0x100);
  mem.add_region(kEv, 0x1000);
  mem.add_region(kFlows, 0x80);
  mem.add_region(kFlow0, 0x400 * 8);
  mem.add_region(kPlayer0, 0x100 * 8);
  mem.add_region(kVtAccept, 0x200);
  assert(mem.write<uptr>(kMain + build.event_mgr_ptr, kHold).has_value());
  assert(mem.write<uptr>(kHold, kMgr).has_value());
  assert(mem.write<uptr>(kVtAccept + 11 * 8, reinterpret_cast<uptr>(&accept_skip)).has_value());
  assert(mem.write<uptr>(kVtRefuse + 11 * 8, reinterpret_cast<uptr>(&refuse_skip)).has_value());
  g_mem = &mem;
}

void test_best_result() {
  test::FakeMemory mem;
  setup(mem);
  set_active_env({&mem, kMain, &build});
  assert(skip_event_timelines() == EventSkip::None);  // no event

  make_event(mem, {Kind::Still, Kind::Refuse, Kind::Accept});
  g_calls = 0;
  assert(skip_event_timelines() == EventSkip::Timeline);
  assert(g_calls == 2);

  make_event(mem, {Kind::Accept, Kind::Refuse, Kind::Still});
  g_calls = 0;
  assert(skip_event_timelines() == EventSkip::Timeline);
  assert(g_calls == 2);

  make_event(mem, {Kind::Null, Kind::Refuse, Kind::NoPlayer});
  assert(skip_event_timelines() == EventSkip::Refused);

  make_event(mem, {Kind::Refuse, Kind::Still});
  assert(skip_event_timelines() == EventSkip::Refused);

  make_event(mem, {Kind::NoPlayer, Kind::Still, Kind::Null});
  assert(skip_event_timelines() == EventSkip::NoTimeline);

  make_event(mem, {Kind::NoPlayer, Kind::Null});
  assert(skip_event_timelines() == EventSkip::None);
  set_active_env({});
}

void test_end_without_timeline() {
  test::FakeMemory mem;
  setup(mem);
  set_active_env({&mem, kMain, &build});
  make_event(mem, {Kind::Still, Kind::Still}, 1);
  assert(skip_current_event() == EventSkip::Ended);
  assert(*mem.read<u64>(flow_at(1) + 0x3B8) == ((1ull << 11) | 3u));
  assert(*mem.read<u64>(flow_at(0) + 0x3B8) == 3u);
  assert(*mem.read<u8>(kEv + 0xF24) == 1u);

  make_event(mem, {Kind::Still, Kind::Accept}, 0);
  assert(skip_current_event() == EventSkip::Timeline);
  set_active_env({});
}

}  // namespace

int main() {
  test_best_result();
  test_end_without_timeline();
  std::printf("test_game_events_skip: all checks passed\n");
  return 0;
}
