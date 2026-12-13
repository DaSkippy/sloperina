// Host test for debug > mark coordinates: the rows of its pages (the markers' columns lined up) for
// lists of markers with short and long names, maps and coordinates.
#include <array>
#include <cassert>
#include <cstdio>
#include <string_view>

#include "app/ui/builder.hpp"
#include "app/ui/menu.hpp"
#include "core/string.hpp"
#include "features/views/markers.hpp"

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

// Every row of every page, as the menu's grid has it.
void hash_pages(Hash& h) {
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
    }
  }
}

}  // namespace

int main() {
  auto& ms = app::menu_system();
  ms.reset();
  app::MenuBuilder root(ms, ms.root_page());
  auto& mk = features::markers_feature();
  mk.on_menu(root);
  ms.finalize_pages();
  mk.clear();
  mk.on_frame(false);
  Hash h;
  hash_pages(h);
  struct Add {
    Vec3 pos;
    std::string_view map, name;
  };
  constexpr std::array<Add, 6> kAdds = {{
      {{1.5f, -2.25f, 3.0f}, "Field", "a"},
      {{-1234.5678f, 0.004f, 99999.99f}, "", "hook 2"},
      {{0.0f, -0.0f, 0.0f}, "Dungeon_Forest_Temple_Basement_Room_Long", "twenty characters ok"},
      {{1e7f, -1e-3f, 12.345f}, "Kakariko", "a name longer than twenty characters"},
      {{-9.999f, 99.995f, -0.005f}, "x", ""},
      {{123.0f, 4567.5f, -89.125f}, "Lake", "browser 6"},
  }};
  for (const Add& a : kAdds) {
    assert(mk.add_marker(a.pos, a.map, a.name, a.name != "a"));
    mk.on_frame(false);
    hash_pages(h);
  }
  mk.remove(0);
  mk.on_frame(false);
  hash_pages(h);
  std::printf("markers pages hash %#llx\n", static_cast<unsigned long long>(h.h));
  assert(h.h == 0xf4fe782a0600eab9ull);
  mk.clear();
  std::puts("test_viewsb_markers: ok");
  return 0;
}
