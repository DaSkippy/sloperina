// Host test for debug > actors: every page quick spawn builds (the picks, the full lists' filter
// lines, counts, name windows and their scroll bars), and the full lists scrolled with their arrows a
// row at a time, past the end and back past the start.
#include <cassert>
#include <cstdio>
#include <string_view>
#include <variant>

#include "app/ui/builder.hpp"
#include "app/ui/menu.hpp"
#include "core/string.hpp"
#include "features/debug/actors_menu.hpp"

using namespace gz;

namespace {

struct Hash {
  u64 h = 0xcbf29ce484222325ull;
  void s(std::string_view t) {
    for (const char c : t)
      h = (h ^ static_cast<u8>(c)) * 0x100000001b3ull;
    h = (h ^ 0xFFu) * 0x100000001b3ull;
  }
  void n(i64 v) {
    FixedString<24> t;
    t.sink().cat(v);
    s(t.view());
  }
};

// Every row of every page with its hint, and each page's inner list (lines first: they set it).
void hash_pages(Hash& h, bool print) {
  auto& ms = app::menu_system();
  for (usize id = 0; id < app::kMaxMenuPages; ++id) {
    const auto* p = ms.page(static_cast<u16>(id));
    if (!p)
      continue;
    h.s(p->title);
    for (usize i = 0; i < p->items.size(); ++i) {
      FixedString<256> line;
      auto out = line.sink();
      app::MenuSystem::item_line(p->items[i], out);
      h.s(line.view());
      h.s(p->items[i].hint);
      if (print)
        std::printf("  %zu/%zu [%s]\n", id, i, line.c_str());
    }
    h.n(p->inner_first);
    h.n(p->inner_rows);
    h.n(p->inner_items);
    h.n(p->inner_top);
    h.s(p->inner_widest);
    if (print)
      std::printf("  %zu inner %d %d %d %d [%.*s]\n", id, p->inner_first, p->inner_rows,
                  p->inner_items, p->inner_top, static_cast<int>(p->inner_widest.size()),
                  p->inner_widest.data());
  }
}

// Presses every scroll arrow whose hint is `hint` `times` times.
void press_arrows(std::string_view hint, int times) {
  auto& ms = app::menu_system();
  for (usize id = 0; id < app::kMaxMenuPages; ++id) {
    auto* p = ms.page(static_cast<u16>(id));
    if (!p)
      continue;
    for (usize i = 0; i < p->items.size(); ++i) {
      auto* d = std::get_if<app::DynamicValueData>(&p->items[i].data);
      if (!d || p->items[i].hint != hint || !d->on_activate)
        continue;
      for (int k = 0; k < times; ++k)
        d->on_activate();
    }
  }
}

}  // namespace

int main() {
  auto& ms = app::menu_system();
  ms.reset();
  app::MenuBuilder root(ms, ms.root_page());
  features::actors_menu_feature().on_menu(root);
  ms.finalize_pages();

  Hash h;
  hash_pages(h, false);
  constexpr std::string_view kDown = "L: scroll down the list (held: keeps going)";
  constexpr std::string_view kUp = "L: scroll up the list (held: keeps going)";
  press_arrows(kDown, 1);
  hash_pages(h, false);
  press_arrows(kDown, 3);
  hash_pages(h, false);
  press_arrows(kUp, 2);
  hash_pages(h, false);
  press_arrows(kDown, 3000);  // past the end: the last window
  hash_pages(h, false);
  press_arrows(kUp, 1);
  hash_pages(h, false);
  press_arrows(kUp, 3000);  // past the start: the first window
  hash_pages(h, false);
  ms.set_open(false);

  std::printf("actors pages hash %#llx\n", static_cast<unsigned long long>(h.h));
  assert(h.h == 0xaf17c52c625f01beull);
  std::puts("test_debug_actors: ok");
  return 0;
}
