// Host test for debug > log and debug > heap: the log page's filter (its choices and hint), arrows and
// rows under each filter with the host's empty log, scrolled both ways, and the heap page's lines.
#include <cassert>
#include <cstdio>
#include <string_view>
#include <variant>

#include "app/ui/builder.hpp"
#include "app/ui/menu.hpp"
#include "core/string.hpp"
#include "features/debug/debuginfo.hpp"

using namespace gz;

namespace {

struct Hash {
  u64 h = 0xcbf29ce484222325ull;
  void s(std::string_view t) {
    for (const char c : t)
      h = (h ^ static_cast<u8>(c)) * 0x100000001b3ull;
    h = (h ^ 0xFFu) * 0x100000001b3ull;
  }
};

// Every row of every page with its hint (lines first: the filter's line sets its hint), and the
// filter's choices.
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
      if (const auto* c = std::get_if<app::ChoiceData>(&p->items[i].data)) {
        for (const auto o : c->options)
          h.s(o);
      }
      if (print)
        std::printf("  %zu/%zu [%s]\n", id, i, line.c_str());
    }
  }
}

template <typename Data>
Data* find_item(std::string_view label, std::string_view hint = {}) {
  auto& ms = app::menu_system();
  for (usize id = 0; id < app::kMaxMenuPages; ++id) {
    auto* p = ms.page(static_cast<u16>(id));
    if (!p)
      continue;
    for (usize i = 0; i < p->items.size(); ++i) {
      if (p->items[i].label != label || (!hint.empty() && p->items[i].hint != hint))
        continue;
      if (auto* d = std::get_if<Data>(&p->items[i].data))
        return d;
    }
  }
  return nullptr;
}

}  // namespace

int main() {
  auto& ms = app::menu_system();
  ms.reset();
  app::MenuBuilder root(ms, ms.root_page());
  features::debuginfo_feature().on_menu(root);
  ms.finalize_pages();

  Hash h;
  hash_pages(h, false);
  auto* filter = find_item<app::ChoiceData>("filter");
  assert(filter && filter->has_binding());
  auto* older = find_item<app::ButtonsData>("", "L: scroll to older (held: keeps going)");
  auto* newer = find_item<app::ButtonsData>("", "L: scroll to newer (held: keeps going)");
  assert(older && newer);
  for (i32 f = 0; f < 3; ++f) {
    filter->write_index(f);
    hash_pages(h, false);
    older->press(0);
    older->press(0);
    hash_pages(h, false);
    newer->press(0);
    hash_pages(h, false);
  }
  filter->write_index(0);
  hash_pages(h, false);

  std::printf("debug log pages hash %#llx\n", static_cast<unsigned long long>(h.h));
  assert(h.h == 0xd1b0d09ef9a5ccb8ull);
  std::puts("test_debug_log: ok");
  return 0;
}
