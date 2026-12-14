// Host test for debug > log and debug > heap: the log page's filter (its choices and hint), arrows and
// rows under each filter with the host's empty log, scrolled both ways, and the heap page's lines; then
// the log page over real lines: the types found for the filter (each once, at most kMaxLogTypes), each
// filter's rows and count, scrolling clamped at both ends, a long line cut at a word, and a filter reset
// when its type is gone.
#include <array>
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <string_view>
#include <variant>

#include "app/ui/builder.hpp"
#include "app/ui/menu.hpp"
#include "core/string.hpp"
#include "fakes/fake_log.hpp"
#include "features/debug/debuginfo.hpp"
#include "render/ui_frame.hpp"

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

// The log page and where its filter is: the newer arrow follows it, then the rows, then the older arrow.
struct LogPage {
  app::MenuPage* page = nullptr;
  usize filter_at = 0;
};

LogPage find_log_page() {
  auto& ms = app::menu_system();
  for (usize id = 0; id < app::kMaxMenuPages; ++id) {
    auto* p = ms.page(static_cast<u16>(id));
    if (!p)
      continue;
    for (usize i = 0; i < p->items.size(); ++i) {
      if (p->items[i].label == "filter" && std::holds_alternative<app::ChoiceData>(p->items[i].data))
        return {p, i};
    }
  }
  return {};
}

constexpr usize kRows = 5;

FixedString<128> item_text(const LogPage& lp, usize i) {
  FixedString<128> line;
  auto out = line.sink();
  app::MenuSystem::item_line(lp.page->items[i], out);
  return line;
}

// The filter's line is "filter  < name >"; the newer arrow shows "<up>  first-last / count" (as the menu
// draws it: the row with index 0 first, which brings the window into range); the rows show `rows`, then
// empty ones.
void expect_page(const LogPage& lp, std::string_view filter, std::string_view arrow,
                 std::initializer_list<std::string_view> rows) {
  FixedString<128> want_filter;
  want_filter.cat("filter  < ", filter, " >");
  FixedString<64> want_arrow;
  want_arrow.cat(static_cast<char>(render::gfx_icon::kUp), "  ", arrow);
  bool ok = item_text(lp, lp.filter_at).view() == want_filter.view();
  std::array<FixedString<128>, kRows> got{};
  for (usize r = 0; r < kRows; ++r)
    got[r] = item_text(lp, lp.filter_at + 2 + r);
  ok = ok && item_text(lp, lp.filter_at + 1).view() == want_arrow.view();
  usize r = 0;
  for (const auto want : rows)
    ok = ok && got[r++].view() == want;
  for (; r < kRows; ++r)
    ok = ok && got[r].empty();
  if (!ok) {
    std::printf("want filter [%s] arrow [%.*s]\n", want_filter.c_str(), static_cast<int>(arrow.size()), arrow.data());
    std::printf("got  [%s] [%s]\n", item_text(lp, lp.filter_at).c_str(), item_text(lp, lp.filter_at + 1).c_str() + 1);
    for (usize k = 0; k < kRows; ++k)
      std::printf("  row %zu [%s]\n", k, got[k].c_str());
  }
  assert(ok);
}

// The filter's choices.
void expect_options(const app::ChoiceData& filter, std::initializer_list<std::string_view> names) {
  (void)filter.read_index();  // the menu reads the filter before it draws its choices: the types are scanned
  assert(filter.options.size() == names.size());
  usize k = 0;
  for (const auto name : names)
    assert(filter.options[k++] == name);
}

// The log over real lines, newest first.
void test_log_lines(app::ChoiceData& filter, app::ButtonsData& older, app::ButtonsData& newer) {
  static constexpr std::array<std::string_view, 11> kLines = {
      "memfile: saved to slot 1",
      "warp: couldn't find entrance 12",
      "event flag: Story_Seen on",  // the flag log's type: not a filter of its own
      "memfile: loaded slot 2",
      "Odd: a capital first",            // not a type: "other"
      "settings: written",
      "memfile: error reading slot 3",
      "a type that is far too long: x",  // the ':' is past where a type ends: "other"
      "remote: a message that is long enough to be cut at a word with an ellipsis at the end",
      "",  // an empty line is skipped
      "warp: done",
  };
  constexpr std::string_view kCut = "remote: a message that is long enough to be cut at a word...";
  test::fake_log().lines = kLines;
  const LogPage lp = find_log_page();
  assert(lp.page);

  filter.write_index(0);
  expect_options(filter, {"all", "problems", "event flags", "memfile", "warp", "other", "settings", "remote"});
  expect_page(lp, "all", "1-5 / 10",
              {kLines[0], kLines[1], kLines[2], kLines[3], kLines[4]});
  older.press(0);
  older.press(0);
  older.press(0);
  expect_page(lp, "all", "4-8 / 10",
              {kLines[3], kLines[4], kLines[5], kLines[6], kLines[7]});
  for (int k = 0; k < 5; ++k)
    older.press(0);  // two past the end: held at the oldest five
  expect_page(lp, "all", "6-10 / 10", {kLines[5], kLines[6], kLines[7], kCut, kLines[10]});
  newer.press(0);
  expect_page(lp, "all", "5-9 / 10", {kLines[4], kLines[5], kLines[6], kLines[7], kCut});
  for (int k = 0; k < 6; ++k)
    newer.press(0);  // past the newest: held at the top
  expect_page(lp, "all", "1-5 / 10",
              {kLines[0], kLines[1], kLines[2], kLines[3], kLines[4]});

  older.press(0);
  filter.write_index(1);  // a new filter starts at its newest
  expect_page(lp, "problems", "1-2 / 2", {kLines[1], kLines[6]});
  older.press(0);  // fewer than a window: nothing to scroll
  expect_page(lp, "problems", "1-2 / 2", {kLines[1], kLines[6]});
  filter.write_index(2);  // the flag log's own list, empty here
  expect_page(lp, "event flags", "0-0 / 0", {});
  filter.write_index(3);
  expect_page(lp, "memfile", "1-3 / 3", {kLines[0], kLines[3], kLines[6]});
  {
    const auto& it = lp.page->items[lp.filter_at];
    assert(it.hint == "which messages:\n  memfile: messages about memfile");
  }
  filter.write_index(4);
  expect_page(lp, "warp", "1-2 / 2", {kLines[1], kLines[10]});
  filter.write_index(5);
  expect_page(lp, "other", "1-2 / 2", {kLines[4], kLines[7]});
  filter.write_index(6);
  expect_page(lp, "settings", "1-1 / 1", {kLines[5]});
  filter.write_index(7);
  expect_page(lp, "remote", "1-1 / 1", {kCut});

  // The chosen type is gone from the log: back to all.
  static constexpr std::array<std::string_view, 1> kOne = {"memfile: only this"};
  test::fake_log().lines = kOne;
  assert(filter.read_index() == 0);
  expect_options(filter, {"all", "problems", "event flags", "memfile"});
  expect_page(lp, "all", "1-1 / 1", {kOne[0]});

  // More types than the filter holds (24), and one seen twice: the first 24 types met, newest first,
  // each once.
  static std::array<FixedString<32>, 31> many{};
  static std::array<std::string_view, 31> many_lines{};
  for (usize k = 0; k < 30; ++k) {
    const char name[3] = {static_cast<char>('a' + k / 5), static_cast<char>('a' + k % 5), 0};
    many[k].cat("type ", std::string_view(name, 2), ": message");
  }
  many[30].assign("type aa: again");
  for (usize k = 0; k < many.size(); ++k)
    many_lines[k] = many[k].view();
  test::fake_log().lines = many_lines;
  filter.write_index(0);
  (void)filter.read_index();
  assert(filter.options.size() == 3 + 24);
  assert(filter.options[3] == "type aa" && filter.options[4] == "type ab" && filter.options[8] == "type ba");
  assert(filter.options[26] == "type ed");  // the 24th type; "type ee" to "type fe" have no filter
  for (usize k = 3; k < filter.options.size(); ++k) {
    for (usize j = 3; j < k; ++j)
      assert(filter.options[j] != filter.options[k]);
  }
  expect_page(lp, "all", "1-5 / 31",
              {many_lines[0], many_lines[1], many_lines[2], many_lines[3], many_lines[4]});
  filter.write_index(3);
  expect_page(lp, "type aa", "1-2 / 2", {many_lines[0], many_lines[30]});
  filter.write_index(26);
  expect_page(lp, "type ed", "1-1 / 1", {many_lines[23]});

  test::fake_log().lines = {};
  filter.write_index(0);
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

  test_log_lines(*filter, *older, *newer);
  std::puts("test_debug_log: ok");
  return 0;
}
