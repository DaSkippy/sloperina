// Host tests for actor_pack_name: a name read through the actor's pack-name pointer, and "no name"
// for no active env, a null actor, a null pointer, a bad character or no end within 64 bytes.
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "core/string.hpp"
#include "fakes/fake_memory.hpp"
#include "game/actors.hpp"
#include "game/builds.hpp"
#include "game/env.hpp"

using namespace gz;
using namespace gz::game;

namespace {

constexpr uptr kMain = 0x10000000;
constexpr uptr kActor = 0x22000000;
constexpr uptr kName = 0x23000000;
constexpr u32 kActorPackName = 0x260;

const auto& build = kBuilds[1];

void put_name(test::FakeMemory& mem, std::string_view s) {
  std::array<u8, 64> raw{};
  std::memcpy(raw.data(), s.data(), s.size() < raw.size() ? s.size() : raw.size());
  assert(mem.write_bytes(kName, raw).has_value());
}

void test_no_env() {
  FixedString<64> out;
  out.assign("stale");
  set_active_env({});
  assert(!actor_pack_name(kActor, out));
  assert(out.view().empty());
  // A memory without a main base or build is not an env either.
  test::FakeMemory mem;
  set_active_env({&mem, 0, nullptr});
  assert(!actor_pack_name(kActor, out));
  set_active_env({});
}

void test_names() {
  test::FakeMemory mem;
  mem.add_region(kActor, 0x1000);
  mem.add_region(kName, 0x40);
  set_active_env({&mem, kMain, &build});
  FixedString<64> out;

  // No pointer yet: no name.
  assert(!actor_pack_name(kActor, out));
  assert(!actor_pack_name(0, out));

  assert(mem.write<uptr>(kActor + kActorPackName, kName).has_value());
  put_name(mem, "Obj_Pot_01");
  assert(actor_pack_name(kActor, out));
  assert(out.view() == "Obj_Pot_01");

  // A null actor gives no name even with a valid env.
  assert(!actor_pack_name(0, out));
  assert(out.view().empty());

  put_name(mem, "");
  assert(!actor_pack_name(kActor, out));
  put_name(mem, "Obj-Pot");
  assert(!actor_pack_name(kActor, out));
  // A byte of 0x80 or more is refused whether char is signed (x86-64) or unsigned (aarch64).
  put_name(mem, "Obj_P\xC3\xB6t");
  assert(!actor_pack_name(kActor, out));
  put_name(mem, std::string_view("AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA", 64));
  assert(!actor_pack_name(kActor, out));

  // A pointer to unmapped memory.
  assert(mem.write<uptr>(kActor + kActorPackName, 0x30000000).has_value());
  assert(!actor_pack_name(kActor, out));
  set_active_env({});
}

}  // namespace

int main() {
  test_no_env();
  test_names();
  std::printf("test_game_pack_name: all checks passed\n");
  return 0;
}
