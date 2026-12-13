// Host test for debug > memory: the address line, the arrows' line and the rows, in every view, over
// mapped, half-mapped and unmapped memory (floats with NaN, infinities and -0 among them), a page
// back and on (at 0 and at the top of the address space), the arrows' hints and the remote reply.
#include <array>
#include <bit>
#include <cassert>
#include <cstdio>
#include <limits>
#include <string_view>
#include <variant>

#include "app/ui/builder.hpp"
#include "app/ui/menu.hpp"
#include "core/string.hpp"
#include "fakes/fake_memory.hpp"
#include "features/debug/memview.hpp"
#include "game/builds.hpp"
#include "game/env.hpp"

using namespace gz;

namespace {

constexpr uptr kMain = 0x10000000;
constexpr uptr kData = 0x30001000;  // 0x100 bytes, read and write
constexpr uptr kRead = 0x30002000;  // 0x40 bytes, read only

struct Hash {
  u64 h = 0xcbf29ce484222325ull;
  void s(std::string_view t) {
    for (const char c : t)
      h = (h ^ static_cast<u8>(c)) * 0x100000001b3ull;
    h = (h ^ 0xFFu) * 0x100000001b3ull;
  }
};

// Every row of the memory page, with its hint.
void hash_page(Hash& h, u16 id, bool print) {
  const auto* p = app::menu_system().page(id);
  assert(p);
  for (usize i = 0; i < p->items.size(); ++i) {
    FixedString<256> line;
    auto out = line.sink();
    app::MenuSystem::item_line(p->items[i], out);
    h.s(line.view());
    h.s(p->items[i].hint);
    if (print)
      std::printf("  [%s]\n", line.c_str());
  }
}

app::DynamicValueData& dyn(u16 id, usize item) {
  auto* p = app::menu_system().page(id);
  assert(p && item < p->items.size());
  auto* d = std::get_if<app::DynamicValueData>(&p->items[item].data);
  assert(d);
  return *d;
}

void fill(test::FakeMemory& mem) {
  mem.add_region(kData, 0x100);
  mem.add_region(kRead, 0x40);
  for (u32 i = 0; i < 0x100; i += 4)
    assert(mem.write<u32>(kData + i, 0x01020304u * (i + 1) ^ 0xA5A5A5A5u).has_value());
  constexpr std::array<f32, 12> kFloats = {
      0.0f, -0.0f, 1.0f, -1.5f, 3.14159265f, 1e30f, -1e-7f, 123456.789f,
      std::numeric_limits<f32>::infinity(), -std::numeric_limits<f32>::infinity(),
      std::numeric_limits<f32>::quiet_NaN(), 9.99999e-39f};
  for (usize i = 0; i < kFloats.size(); ++i)
    assert(mem.write<u32>(kData + 0x80 + i * 4, std::bit_cast<u32>(kFloats[i])).has_value());
  assert(mem.write<u64>(kRead, 0xFEDCBA9876543210ull).has_value());
  mem.set_perm(kRead, static_cast<u32>(platform::MemPerm::Read));
}

}  // namespace

int main() {
  test::FakeMemory mem;
  fill(mem);
  const auto& build = game::kBuilds[1];
  game::set_active_env({&mem, kMain, &build});

  auto& ms = app::menu_system();
  ms.reset();
  app::MenuBuilder root(ms, ms.root_page());
  auto& mv = features::memview_feature();
  mv.on_menu(root);
  ms.finalize_pages();
  // main's start shown first
  assert(mv.base_addr() == kMain);

  Hash h;
  mv.open_at(kData, features::MemViewFormat::Byte);
  const u16 id = ms.current_page();
  hash_page(h, id, false);

  constexpr std::array<uptr, 7> kAt = {kData,        kData + 0x80, kData + 0xC8, kData - 0x20,
                                       kRead - 0x8,  0,            ~uptr{0}};
  for (i32 view = 0; view < 5; ++view) {
    for (const uptr at : kAt) {
      mv.open_at(at, static_cast<features::MemViewFormat>(view));
      hash_page(h, id, false);
    }
  }

  // A page back and on: the address line's d-left/right.
  mv.open_at(kData, features::MemViewFormat::Word);
  dyn(id, 0).on_change(-1);
  assert(mv.base_addr() == kData - 12 * 8);
  dyn(id, 0).on_change(1);
  dyn(id, 0).on_change(1);
  assert(mv.base_addr() == kData + 12 * 8);
  hash_page(h, id, false);
  mv.open_at(0x20, features::MemViewFormat::Word);
  dyn(id, 0).on_change(-1);
  assert(mv.base_addr() == 0);
  mv.open_at(~uptr{0}, features::MemViewFormat::Halfword);
  dyn(id, 0).on_change(1);
  hash_page(h, id, false);

  // The arrows: d-left/right picks one (its hint), a row's d-left/right pages.
  mv.open_at(kData, features::MemViewFormat::Byte);
  dyn(id, 3).on_change(1);
  hash_page(h, id, false);
  dyn(id, 3).on_change(-1);
  hash_page(h, id, false);
  dyn(id, 4).on_change(1);
  assert(mv.base_addr() == kData + 12 * 8);

  std::array<char, 64> reply{};
  StringSink out(reply);
  assert(mv.remote_memview("", out));
  h.s(out.view());
  std::printf("reply [%.*s]\n", static_cast<int>(out.view().size()), out.view().data());

  std::printf("memview pages hash %#llx\n", static_cast<unsigned long long>(h.h));
  assert(h.h == 0xbf307412ce277d05ull);
  game::set_active_env({});
  std::puts("test_debug_memview: ok");
  return 0;
}
