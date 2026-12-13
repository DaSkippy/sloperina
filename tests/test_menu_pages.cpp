// Host test for the menu as the features build it: every page's panel with the cursor on each of its
// rows (the breadcrumb, the widths, the hint rows, the scrolling, the values), every choice's options,
// save management's named archives page (its buttons and their hints, built again and again), and the
// keyboard driven through its rows and keys, over a closed menu and over a deep page.
#include <array>
#include <cassert>
#include <cstdio>
#include <string_view>

#include "app/binds.hpp"
#include "app/feature.hpp"
#include "app/ui/builder.hpp"
#include "app/ui/menu.hpp"
#include "app/ui/osk.hpp"
#include "core/string.hpp"
#include "render/cpu_ui.hpp"

using namespace gz;
using namespace gz::app;

namespace {

struct Hash {
  u64 h = 0xcbf29ce484222325ull;
  void b(u64 v) { h = (h ^ v) * 0x100000001b3ull; }
  void s(std::string_view t) {
    for (const char c : t)
      b(static_cast<u8>(c));
    b(0x1FFu);
  }
  template <usize N>
  void a(const std::array<char, N>& t) {
    s(cstr_view(t.data(), t.size()));
  }
};

void hash_panel(Hash& h, const render::TextPanel& p) {
  for (const i64 v : {i64{p.visible}, i64{p.is_menu}, i64{p.edit_alone}, i64{p.has_any_hint},
                      i64{p.title_rows}, i64{p.hint_rows}, i64{p.x}, i64{p.y}, i64{p.scale},
                      static_cast<i64>(p.cols), static_cast<i64>(p.rows), i64{p.scroll_first},
                      i64{p.scroll_visible}, i64{p.scroll_total}, i64{p.scroll_top}, i64{p.inner_first},
                      i64{p.inner_visible}, i64{p.inner_total}, i64{p.inner_top}, i64{p.inner_indent},
                      i64{p.translated}})
    h.b(static_cast<u64>(v));
  h.a(p.crumb);
  h.a(p.hint);
  h.a(p.inner_widest);
  for (usize r = 0; r < render::kPanelRows; ++r) {
    const render::RowMeta& m = p.row_meta[r];
    for (const i64 v : {i64{static_cast<u8>(m.kind)}, i64{m.indent}, i64{m.selected}, i64{m.plain},
                        i64{m.is_choice}, i64{m.grid}, i64{m.shifted}, i64{m.squeeze_from},
                        i64{m.cursor_start}, i64{m.cursor_len}, i64{static_cast<int>(m.icon)},
                        i64{m.gfx_icon}})
      h.b(static_cast<u64>(v));
    h.a(m.label);
    h.a(m.value);
    h.a(m.widest);
  }
  for (const render::TextCell& c : p.cells) {
    h.b(c.ch);
    h.b(c.rgb);
  }
}

void press_osk(Command c) {
  auto& bm = binds();
  bm.update(0);
  bm.fire(c);
  (void)ui::osk().update_binds(bm);
  bm.cancel(c);
  bm.update(0);
}

void build() {
  auto& ms = menu_system();
  ms.reset();
  MenuBuilder root(ms, ms.root_page());
  for (Feature* f : feature_registry())
    if (f)
      f->on_menu(root);
  root.back("close");
  ms.finalize_pages();
}

// Every page, the cursor on each row in turn.
usize walk_pages(Hash& h) {
  auto& ms = menu_system();
  usize panels = 0;
  ms.set_open(true);
  for (usize id = 0; id < kMaxMenuPages; ++id) {
    const MenuPage* p = ms.page(static_cast<u16>(id));
    if (!p)
      continue;
    ms.goto_page(static_cast<u16>(id));
    h.s(p->title);
    for (const u16 s : ms.page_stack())
      h.b(s);
    for (usize i = 0; i < p->items.size(); ++i) {
      if (const auto* ch = std::get_if<ChoiceData>(&p->items[i].data))
        for (const std::string_view o : ch->options)
          h.s(o);
      FixedString<256> line;
      auto out = line.sink();
      MenuSystem::item_line(p->items[i], out);
      h.s(line.view());
    }
    for (usize i = 0; i < p->items.size(); ++i) {
      ms.show_item(i);
      render::TextPanel panel{};
      ms.render(panel, 2);
      hash_panel(h, panel);
      ++panels;
    }
  }
  return panels;
}

const MenuPage* find_page(std::string_view title, u16& id) {
  auto& ms = menu_system();
  for (usize i = 0; i < kMaxMenuPages; ++i)
    if (const MenuPage* p = ms.page(static_cast<u16>(i)); p && p->title == title) {
      id = static_cast<u16>(i);
      return p;
    }
  return nullptr;
}

// save management > manage archives > named archives, built by its row's action, with each of its
// buttons picked.
void named_archives(Hash& h) {
  auto& ms = menu_system();
  u16 manage = 0, named = 0;
  const MenuPage* mp = find_page("manage archives", manage);
  assert(mp && !mp->items.empty());
  const auto* open_named = std::get_if<ActionData>(&mp->items[0].data);
  assert(open_named && open_named->fn);
  for (int round = 0; round < 3; ++round) {
    ms.set_open(true);
    open_named->fn();
    const MenuPage* np = find_page("named archives", named);
    assert(np && ms.current_page() == named);
    MenuPage* page = ms.page(named);
    for (usize i = 0; i < page->items.size(); ++i) {
      FixedString<256> line;
      auto out = line.sink();
      MenuSystem::item_line(page->items[i], out);
      h.s(line.view());
      auto* bd = std::get_if<ButtonsData>(&page->items[i].data);
      if (!bd)
        continue;
      h.b(bd->n_parts);
      for (const std::string_view hint : bd->part_hints)
        h.s(hint);
      for (u8 part = 0; part < bd->n_parts + 1; ++part) {
        bd->part = part;
        ms.show_item(i);
        render::TextPanel panel{};
        ms.render(panel, 2);
        hash_panel(h, panel);
      }
      bd->part = 0;
    }
  }
  ms.set_open(false);
}

// The keyboard driven by a fixed run of presses, opened again whenever it closes.
void keyboard(Hash& h, std::string_view initial, usize max_len) {
  auto& k = ui::osk();
  u32 seed = 12345u + static_cast<u32>(initial.size() * 7 + max_len);
  constexpr std::array<Command, 9> kCmds = {Command::MenuDown,  Command::MenuDown,  Command::MenuUp,
                                            Command::MenuRight, Command::MenuRight, Command::MenuLeft,
                                            Command::MenuSelect, Command::MenuSelect, Command::MenuRight};
  k.open("name", initial, max_len, {});
  for (int step = 0; step < 1500; ++step) {
    if (!k.active())
      k.open(step % 2 ? "a much longer title for the keyboard" : "name", initial, max_len, {});
    seed = seed * 1103515245u + 12345u;
    const Command c = kCmds[(seed >> 16) % kCmds.size()];
    // ok and return close it: not too often
    if (c == Command::MenuSelect && (k.row() == 0 || k.on_return()) && (seed >> 8) % 4 != 0)
      continue;
    press_osk(c);
    h.b(static_cast<u64>(k.row()));
    h.b(k.cursor());
    h.b(k.active());
    h.s(k.text());
    FixedString<128> line;
    auto out = line.sink();
    k.row_line(out);
    h.s(line.view());
    render::TextPanel panel{};
    k.render(panel);
    hash_panel(h, panel);
  }
  k.close();
}

}  // namespace

int main() {
  build();
  Hash pages;
  const usize panels = walk_pages(pages);
  std::printf("menu pages hash %#llx (%zu panels)\n", static_cast<unsigned long long>(pages.h), panels);

  Hash named;
  named_archives(named);
  std::printf("named archives hash %#llx\n", static_cast<unsigned long long>(named.h));

  Hash keys;
  for (const usize max_len : {usize{0}, usize{12}, usize{63}, usize{100}})
    for (const std::string_view initial : {std::string_view{}, std::string_view("ab"),
                                           std::string_view("0123456789012345678901234567890123456789"
                                                            "01234567890123456789012345")}) {
      menu_system().set_open(false);
      keyboard(keys, initial, max_len);
      // over the menu, on a page some way down
      u16 id = 0;
      if (find_page("named archives", id)) {
        menu_system().set_open(true);
        menu_system().goto_page(id);
      }
      keyboard(keys, initial, max_len);
      menu_system().set_open(false);
    }
  std::printf("keyboard hash %#llx\n", static_cast<unsigned long long>(keys.h));

  std::fflush(stdout);
  assert(pages.h == 0x33ef13b266d9f3eeull);
  assert(named.h == 0xaed3b535046d5f1full);
  assert(keys.h == 0x89006cb5218c1711ull);
  std::puts("test_menu_pages: ok");
  return 0;
}
