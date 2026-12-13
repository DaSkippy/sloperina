// The watches: the jump height's text and pointer chain, settings.ini's watch_list (its
// encoding), the list, the box on screen, and locks held whatever is shown.
#include <cassert>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "app/settings.hpp"
#include "fakes/fake_fs.hpp"
#include "fakes/fake_memory.hpp"
#include "features/link/levitate.hpp"
#include "features/views/watches.hpp"
#include "game/builds.hpp"
#include "game/env.hpp"
#include "render/cpu_ui.hpp"

using namespace gz;
using namespace gz::features;
using W = BuiltinWatch;

namespace {

static_assert(static_cast<int>(W::X) == 0 && static_cast<int>(W::Airwall) == 16 &&
                  static_cast<int>(W::JsHeight) == 17,
              "keep saved watch ids stable");
static_assert(static_cast<int>(W::Safety) == 18 && static_cast<int>(W::SafetyFlags) == 19 &&
                  static_cast<int>(W::TimeOfDay) == 20 && static_cast<int>(W::DoorClose) == 21 &&
                  static_cast<int>(W::Drown) == 22 && static_cast<int>(W::FadeOut) == 23 &&
                  static_cast<int>(W::Respawn) == 24 && static_cast<int>(W::DrownState) == 25 &&
                  static_cast<int>(W::RespawnX) == 26 && static_cast<int>(W::RespawnY) == 27 &&
                  static_cast<int>(W::RespawnZ) == 28 && kBuiltinWatchCount == 29,
              "keep saved watch ids stable");

std::string js_text(std::optional<f32> h) {
  std::array<char, 48> buf{};
  StringSink out(buf);
  WatchesFeature::format_js_height(h, out);
  std::string s(out.view());
  // Some C libraries write three exponent digits.
  if (const auto e = s.find("e+0"); e != std::string::npos && s.size() - e == 6)
    s.erase(e + 2, 1);
  return s;
}

void test_values() {
  assert(js_text(FLT_MAX) == "Max");
  assert(js_text(std::nextafter(FLT_MAX, 0.0f)) == "3.40282326e+38");  // still a number
  assert(js_text(100.7f) == "100.699997");
  assert(js_text(100.7001f) == "100.700104");
  assert(js_text(-12.125f) == "-12.125");
  assert(js_text(0.0f) == "0");
  assert(js_text(std::nullopt) == "N/A");
}

// [[link + 0x270] + 0x358] + 0x18E8
void test_chain() {
  test::FakeMemory mem;
  constexpr uptr kLink = 0x2300000000, kComps = 0x2300001000, kPlayer = 0x2300002000;
  mem.add_region(kLink, 0x400);
  mem.add_region(kComps, 0x400);
  mem.add_region(kPlayer, 0x2000);
  (void)mem.write<uptr>(kLink + 0x270, kComps);
  (void)mem.write<uptr>(kComps + 0x358, kPlayer);
  (void)mem.write<f32>(kPlayer + 0x18E8, 42.5f);
  assert(WatchesFeature::read_js_height(kLink, mem) == 42.5f);
  assert(WatchesFeature::reset_js_height(kLink, mem));
  assert(WatchesFeature::read_js_height(kLink, mem) == FLT_MAX);
  (void)mem.write<uptr>(kComps + 0x358, kPlayer + 1);  // misaligned
  assert(!WatchesFeature::read_js_height(kLink, mem) && !WatchesFeature::reset_js_height(kLink, mem));
  (void)mem.write<uptr>(kComps + 0x358, 0xDEAD0000);  // unmapped
  assert(!WatchesFeature::read_js_height(kLink, mem));
  (void)mem.write<uptr>(kComps + 0x358, 0);
  assert(!WatchesFeature::read_js_height(kLink, mem));
  assert(!WatchesFeature::read_js_height(0, mem));
}

void load(test::FakeFileSystem& fs, const char* text) {
  assert(fs.write_file(app::kSettingsPath,
                       std::span<const u8>(reinterpret_cast<const u8*>(text), std::strlen(text)))
             .has_value());
  assert(app::load_settings(fs).has_value());
}

std::string saved(test::FakeFileSystem& fs) {
  assert(app::save_settings(fs).has_value());
  return fs.read_text(app::kSettingsPath);
}

void test_settings() {
  auto& w = watches_feature();
  test::FakeFileSystem fs;
  (void)fs.mount();
  load(fs, "watch_list=16:0:1,2:2:0,0:1:1\nwatch_label_2=east\nwatches_shown=0\nwatch_position=3\n");
  assert(w.count() == 4 && w.entry(3)->id == static_cast<i16>(W::JsHeight) && !w.entry(3)->hidden);
  assert(w.entry(0)->id == static_cast<i16>(W::Airwall) && w.entry(0)->hidden);
  assert(w.entry(1)->id == static_cast<i16>(W::Z) && w.entry(1)->label.view() == "east" &&
         w.builtin_type(static_cast<i32>(W::Z)) == 2);
  assert(w.entry(2)->id == static_cast<i16>(W::X) && w.entry(2)->hidden &&
         w.builtin_type(static_cast<i32>(W::X)) == 1);
  assert(!w.show_hud && w.watches_corner == 3);

  w.set_hidden(3, true);
  w.set_label(3, "custom JS");
  w.move(3, -1);
  std::string text = saved(fs);
  assert(text.find("watch_list=16:0:1,2:2:0,17:0:1,0:1:1\n") != std::string::npos);
  assert(text.find("watch_label_17=custom JS\n") != std::string::npos);
  assert(text.find("watch_label_2=east\n") != std::string::npos);
  assert(text.find("watches_shown=0\n") != std::string::npos);
  assert(text.find("watch_position=3\n") != std::string::npos);

  w.set_list({});
  assert(app::load_settings(fs).has_value());
  assert(w.count() == 4 && w.entry(2)->id == static_cast<i16>(W::JsHeight) && w.entry(2)->hidden);
  assert(w.entry(2)->label.view() == "custom JS");
  assert(!w.add(W::JsHeight));
  w.remove(2);
  (void)saved(fs);
  assert(app::load_settings(fs).has_value());
  assert(w.count() == 4 && w.entry(3)->id == static_cast<i16>(W::JsHeight));  // there after a restart
  assert(!w.entry(3)->hidden);

  load(fs, "watches=5\n");  // the bit mask before watch_list
  assert(w.count() == 3 && w.entry(0)->id == static_cast<i16>(W::X) &&
         w.entry(1)->id == static_cast<i16>(W::Z) && w.entry(2)->id == static_cast<i16>(W::JsHeight));
  load(fs, "watch_list=\n");
  assert(w.count() == 1 && w.entry(0)->id == static_cast<i16>(W::JsHeight));
  load(fs, "watch_list=21:0:0,22:0:0,5:0:0\n");  // actor-bound watches aren't kept
  assert(w.count() == 2 && w.entry(0)->id == static_cast<i16>(W::Speed));
  // ids too big for any watch, past i64 too: skipped, nothing written out of the lists
  load(fs, "watch_list=9223372036854775808:1:1,18446744073709551621:3:0,99999999999999999999999:0:0,5:0:0\n");
  assert(w.count() == 2 && w.entry(0)->id == static_cast<i16>(W::Speed) && !w.entry(0)->hidden);
  {  // a saved display type past its watch's types: taken round them, and written back so
    const i32 n = static_cast<i32>(WatchesFeature::type_names(static_cast<i32>(W::Speed)).size());
    assert(n > 1 && n < 15);
    load(fs, ("watch_list=5:" + std::to_string(n + 1) + ":0\n").c_str());
    i32 current = -1;
    (void)w.entry_types(*w.entry(0), current);
    assert(w.builtin_type(static_cast<i32>(W::Speed)) == 1 && current == 1);
    assert(saved(fs).find("watch_list=5:1:0") != std::string::npos);
    load(fs, "watch_list=21:0:0,22:0:0,5:0:0\n");
  }

  assert(w.add_memory(0x10000, WatchType::F32) && w.entry(w.count() - 1)->id == kWatchMemory);
  assert(!w.add_memory(0x10000, WatchType::X32));  // one per address
  assert(w.add(W::DoorClose));
  text = saved(fs);
  assert(text.find("watch_list=5:0:0,17:0:0\n") != std::string::npos);  // nor memory watches

  load(fs, "watch_x=500\nwatch_y=1001\ninput_display_style=7\ninput_display_parts=5\n");
  assert(w.watches_x == 30 && w.watches_y == 600);  // out of range: kept
  assert(w.input_display_style == 0 && w.input_display_lstick && !w.input_display_rstick &&
         w.input_display_buttons);
  load(fs, "watch_x=500\nwatch_y=1000\nwatch_position=9\n");
  assert(w.watches_x == 500 && w.watches_y == 1000 && w.watches_corner == 3);
}

void test_hud() {
  auto& w = watches_feature();
  w.set_list({});
  w.show_hud = true;
  render::CpuUiFrame ui{};
  w.on_ui_frame(ui);
  assert(ui.watches.visible && ui.watches.count == 1);
  assert(std::string(ui.watches.rows[0].label.data()) == "jump height");
  assert(std::string(ui.watches.rows[0].value.data()) == "N/A");  // no game here

  w.set_label(0, "abcdefghijkl");
  assert(w.toggle_lock(0) == false);  // nothing to lock without the game
  w.set_label(0, "");

  w.set_hidden(0, true);
  ui = {};
  w.on_ui_frame(ui);
  assert(!ui.watches.visible);
  w.set_hidden(0, false);
  w.show_hud = false;
  ui = {};
  w.on_ui_frame(ui);
  assert(!ui.watches.visible);
  w.show_hud = true;
}

// A locked memory watch is held each frame, shown or not.
void test_lock() {
  test::FakeMemory mem;
  constexpr uptr kMain = 0x10000000, kAddr = 0x2500000000;
  mem.add_region(kAddr, 0x100);
  game::set_active_env({&mem, kMain, &game::kBuilds[1]});
  auto& w = watches_feature();
  w.set_list({});
  (void)mem.write<f32>(kAddr + 4, 42.5f);
  assert(w.add_memory(kAddr + 4, WatchType::F32));
  const usize i = w.count() - 1;
  std::array<char, 32> buf{};
  StringSink text(buf);
  w.entry_text(*w.entry(i), text);
  assert(text.view() == "42.5");
  assert(w.toggle_lock(i) && w.entry_is_locked(*w.entry(i)));
  // the padlock after the label, the label cut to fit it in 12 cells; the name itself kept whole
  std::array<char, 32> lbuf{};
  StringSink label(lbuf);
  w.entry_display_label(*w.entry(i), label);
  assert(label.view() == "2500000004 \x80");
  w.set_label(i, "abcdefghijkl");
  label.clear();
  w.entry_display_label(*w.entry(i), label);
  assert(label.view() == "abcdefghijk\x80");
  assert(w.entry(i)->label.view() == "abcdefghijkl");
  w.set_label(i, "");
  (void)mem.write<f32>(kAddr + 4, 1.0f);
  w.show_hud = false;
  w.set_hidden(i, true);
  w.on_frame(false);
  assert(mem.read<f32>(kAddr + 4).value_or(0) == 42.5f);
  (void)mem.write<f32>(kAddr + 4, 2.0f);
  w.on_frame(true);  // with the menu open too
  assert(mem.read<f32>(kAddr + 4).value_or(0) == 42.5f);
  w.entry_set_type(i, static_cast<i32>(WatchType::U8));  // a new type holds what's there now
  assert(w.entry(i)->locked && w.entry(i)->locked_size == 1);
  assert(w.toggle_lock(i) && !w.entry_is_locked(*w.entry(i)));
  (void)mem.write<f32>(kAddr + 4, 3.0f);
  w.on_frame(false);
  assert(mem.read<f32>(kAddr + 4).value_or(0) == 3.0f);
  text.clear();
  w.entry_set_type(i, static_cast<i32>(WatchType::X64));
  w.entry_text(*w.entry(i), text);
  assert(text.view() == "0x0040400000");
  w.show_hud = true;
  game::set_active_env({});
}


// --- the jump height with Link in memory ---------------------------------------------------------

// Link as the game has him: main's slot -> holder -> actor (Link's vtable); actor +0x270 -> components,
// +0x358 -> the player component, +0x18E8 -> the jump height. Two players, A and B, to move him between.
struct LinkWorld {
  static constexpr uptr kMain = 0x10000000, kHolder = 0x20000000, kActor = 0x23000000, kComps = 0x23001000;
  static constexpr uptr kPlayerA = 0x23010000, kPlayerB = 0x23020000;
  static constexpr u32 kJs = 0x18E8;
  test::FakeMemory mem;
  const game::BuildOffsets& build = game::kBuilds[1];

  LinkWorld() {
    const auto& lp = build.link_paths[0];
    mem.add_region(kMain + lp.global, 0x100);
    mem.add_region(kHolder, lp.member + 0x100);
    mem.add_region(kActor, 0x400);
    mem.add_region(kComps, 0x400);
    mem.add_region(kPlayerA, 0x2000);
    mem.add_region(kPlayerB, 0x2000);
    assert(mem.write<uptr>(kMain + lp.global, kHolder).has_value());
    assert(mem.write<uptr>(kHolder + lp.member, kActor).has_value());
    assert(mem.write<uptr>(kActor, kMain + build.vt_linkobj).has_value());
    assert(mem.write<uptr>(kActor + 0x270, kComps).has_value());
    point_at(kPlayerA);
    for (const uptr p : {kPlayerA, kPlayerB}) {  // the floats around it, to see that only it is written
      put(p + kJs - 4, p == kPlayerA ? 123.0f : 321.0f);
      put(p + kJs + 4, p == kPlayerA ? -123.0f : -321.0f);
    }
    game::set_active_env({&mem, kMain, &build});
  }
  ~LinkWorld() { game::set_active_env({}); }
  void point_at(uptr player) { assert(mem.write<uptr>(kComps + 0x358, player).has_value()); }
  void put(uptr a, f32 v) { assert(mem.write<f32>(a, v).has_value()); }
  f32 get(uptr a) { return mem.read<f32>(a).value_or(-1.0f); }
  f32 js(uptr player = kPlayerA) { return get(player + kJs); }
};

usize js_index() {
  auto& w = watches_feature();
  for (usize i = 0; i < w.count(); ++i)
    if (w.entry(i)->id == static_cast<i16>(W::JsHeight))
      return i;
  assert(false);
  return 0;
}

std::string watch_text(usize i) {
  std::array<char, 48> buf{};
  StringSink out(buf);
  watches_feature().entry_text(*watches_feature().entry(i), out);
  return std::string(out.view());
}

// The watch's text through the live chain: each link null, past the end of memory, unmapped,
// misaligned; a link unreadable for a moment and read again at once; the text cut to fit.
void test_js_chain_text() {
  auto& w = watches_feature();
  w.set_list({});
  LinkWorld g;
  const usize i = js_index();
  g.put(LinkWorld::kPlayerA + LinkWorld::kJs, FLT_MAX);
  assert(watch_text(i) == "Max");
  g.put(LinkWorld::kPlayerA + LinkWorld::kJs, 1.0f);
  assert(watch_text(i) == "1");
  const uptr slots[] = {LinkWorld::kHolder + g.build.link_paths[0].member, LinkWorld::kActor + 0x270,
                        LinkWorld::kComps + 0x358};
  const uptr good[] = {LinkWorld::kActor, LinkWorld::kComps, LinkWorld::kPlayerA};
  for (usize k = 0; k < 3; ++k) {
    for (const uptr bad : {uptr{0}, ~uptr{0} - 7, uptr{0xDEAD0000}, good[k] + 1}) {
      assert(g.mem.write<uptr>(slots[k], bad).has_value());
      assert(watch_text(i) == "N/A");
    }
    assert(g.mem.write<uptr>(slots[k], good[k]).has_value());
    assert(watch_text(i) == "1");
  }
  for (const uptr hole : {LinkWorld::kActor + 0x270, LinkWorld::kComps + 0x358, LinkWorld::kPlayerA + LinkWorld::kJs}) {
    g.mem.add_hole(hole, 8);
    assert(watch_text(i) == "N/A");
    g.mem.clear_holes();
    assert(watch_text(i) == "1");  // back on the very next read
  }
  // Moved: both pointers followed afresh.
  g.put(LinkWorld::kPlayerB + LinkWorld::kJs, -12.125f);
  g.point_at(LinkWorld::kPlayerB);
  assert(watch_text(i) == "-12.125");
  g.point_at(LinkWorld::kPlayerA);
  g.put(LinkWorld::kPlayerA + LinkWorld::kJs, FLT_MAX);
  char small[4] = {'x', 'x', 'x', 'x'};
  StringSink cut(std::span(small, 3));
  w.entry_text(*w.entry(i), cut);
  assert(small[2] == 0 && small[3] == 'x');
}

// On screen with a real value; the padlock when locked; hidden one by one or all together.
void test_js_hud() {
  auto& w = watches_feature();
  w.set_list({});
  LinkWorld g;
  g.put(LinkWorld::kPlayerA + LinkWorld::kJs, FLT_MAX);
  w.show_hud = true;
  render::CpuUiFrame ui{};
  w.on_ui_frame(ui);
  assert(ui.watches.visible && ui.watches.count == 1);
  assert(std::string(ui.watches.rows[0].label.data()) == "jump height");
  assert(std::string(ui.watches.rows[0].value.data()) == "Max");
  assert(w.toggle_lock(0) && w.entry_is_locked(*w.entry(0)));
  ui = {};
  w.on_ui_frame(ui);
  assert(std::string(ui.watches.rows[0].label.data()) == "jump height\x80");
  assert(std::string(ui.watches.rows[0].value.data()) == "Max");
  std::array<char, 32> lbuf{};
  StringSink label(lbuf);
  w.entry_label(*w.entry(0), label);
  assert(label.view() == "jump height");  // the padlock is not part of the name
  assert(w.toggle_lock(0) && !w.entry_is_locked(*w.entry(0)));
  ui = {};
  w.on_ui_frame(ui);
  assert(std::string(ui.watches.rows[0].label.data()) == "jump height");
  w.set_hidden(0, true);
  ui = {};
  w.on_ui_frame(ui);
  assert(!ui.watches.visible);
  w.set_hidden(0, false);
  w.show_hud = false;
  ui = {};
  w.on_ui_frame(ui);
  assert(!ui.watches.visible);
  w.show_hud = true;
}

// Reset and lock: exactly four bytes written; held with the box hidden, the menu open and the watch
// hidden; never through a read-only mapping or a broken chain; only the target found now is written;
// unlocking, locking again and removing the watch.
void test_js_reset_lock() {
  auto& w = watches_feature();
  w.set_list({});
  LinkWorld g;
  const usize i = js_index();
  const uptr a = LinkWorld::kPlayerA + LinkWorld::kJs, b = LinkWorld::kPlayerB + LinkWorld::kJs;
  assert(!w.entry_is_locked(*w.entry(i)));  // off by default
  g.put(a, 42.5f);
  g.put(b, 321.0f);
  assert(watch_text(i) == "42.5" && g.get(a) == 42.5f);  // viewing a watch never writes
  assert(WatchesFeature::reset_js_height(LinkWorld::kActor, g.mem));
  assert(g.get(a) == FLT_MAX && g.get(a - 4) == 123.0f && g.get(a + 4) == -123.0f);
  g.put(a, 43.2f);  // the game changes it after a one-shot reset
  w.on_frame(false);
  assert(g.get(a) == 43.2f);

  assert(WatchesFeature::reset_js_height(LinkWorld::kActor, g.mem) && w.toggle_lock(i));  // holds Max
  assert(w.entry_is_locked(*w.entry(i)));
  w.show_hud = false;
  w.on_frame(false);
  assert(g.get(a) == FLT_MAX);  // held with the box hidden
  g.put(a, 44.0f);
  w.on_frame(true);
  assert(g.get(a) == FLT_MAX);  // with the menu open
  w.set_hidden(i, true);
  g.put(a, 45.0f);
  w.on_frame(false);
  assert(g.get(a) == FLT_MAX);  // with the watch itself hidden

  g.put(a, 47.0f);
  g.mem.set_perm(LinkWorld::kPlayerA, static_cast<u32>(platform::MemPerm::Read));
  assert(!WatchesFeature::reset_js_height(LinkWorld::kActor, g.mem));
  w.on_frame(false);
  assert(g.get(a) == 47.0f);  // a read-only mapping is never written
  g.mem.set_perm(LinkWorld::kPlayerA, static_cast<u32>(platform::MemPerm::ReadWrite));
  for (const uptr hole : {LinkWorld::kActor + 0x270, LinkWorld::kComps + 0x358}) {
    g.mem.add_hole(hole, 8);
    assert(!WatchesFeature::reset_js_height(LinkWorld::kActor, g.mem));
    w.on_frame(false);
    assert(g.get(a) == 47.0f);
    g.mem.clear_holes();
  }
  for (const uptr bad : {uptr{0}, ~uptr{0} - 7, LinkWorld::kPlayerA + 1}) {
    g.point_at(bad);
    assert(!WatchesFeature::reset_js_height(LinkWorld::kActor, g.mem));
    w.on_frame(false);
    assert(g.get(a) == 47.0f);
  }

  // Link's player component replaced: only the target found now is written.
  g.point_at(LinkWorld::kPlayerB);
  w.on_frame(false);
  assert(g.get(b) == FLT_MAX && g.get(a) == 47.0f);
  assert(g.get(a - 4) == 123.0f && g.get(a + 4) == -123.0f && g.get(b - 4) == 321.0f && g.get(b + 4) == -321.0f);
  assert(w.toggle_lock(i) && !w.entry_is_locked(*w.entry(i)));
  g.put(b, 12.2f);
  w.on_frame(false);
  assert(g.get(b) == 12.2f);  // unlocked: no more writes
  assert(w.toggle_lock(i));   // a lock holds whatever value it finds
  g.put(b, 13.0f);
  w.on_frame(false);
  assert(g.get(b) == 12.2f);
  w.remove(i);
  g.put(b, 14.0f);
  w.on_frame(false);
  assert(g.get(b) == 14.0f);  // the lock is the watch's: removing the watch ends it
  w.show_hud = true;
  w.set_list({});
}

// settings.ini: saved at most every 2 s and not while the menu is open; levitate_speed 0 kept, -1
// refused; without an SD card the jump height stays in the list.
void test_settings_timing() {
  auto& w = watches_feature();
  test::FakeFileSystem fs;
  (void)fs.mount();
  load(fs, "watch_list=0:0:0\n");
  (void)saved(fs);
  const std::string before = fs.read_text(app::kSettingsPath);
  w.set_label(0, "east");
  for (int f = 0; f < 200; ++f)
    app::settings_frame(fs, true);  // the menu open: not yet
  assert(fs.read_text(app::kSettingsPath) == before);
  int frames = 0;
  while (fs.read_text(app::kSettingsPath) == before && frames < 1000) {
    app::settings_frame(fs, false);
    ++frames;
  }
  assert(fs.read_text(app::kSettingsPath).find("watch_label_0=east\n") != std::string::npos);
  w.set_label(0, "west");
  for (int f = 0; f < 119; ++f)
    app::settings_frame(fs, false);
  assert(fs.read_text(app::kSettingsPath).find("watch_label_0=east\n") != std::string::npos);
  app::settings_frame(fs, false);  // 2 s after the last save
  assert(fs.read_text(app::kSettingsPath).find("watch_label_0=west\n") != std::string::npos);

  auto& lev = levitate_feature();
  lev.speed = 4;
  load(fs, "levitate_speed=0\n");
  assert(lev.speed == 0);
  assert(saved(fs).find("levitate_speed=0\n") != std::string::npos);
  load(fs, "levitate_speed=-1\n");
  assert(lev.speed == 0);  // a negative speed is ignored
  load(fs, "levitate_speed=4\n");
  assert(lev.speed == 4);

  w.set_list({});
  test::FakeFileSystem no_sd;
  no_sd.no_card = true;
  assert(!app::load_settings(no_sd).has_value());
  assert(w.has(W::JsHeight));
}

}  // namespace

int main() {
  test_values();
  test_chain();
  test_settings();
  test_hud();
  test_lock();
  test_js_chain_text();
  test_js_hud();
  test_js_reset_lock();
  test_settings_timing();
  std::printf("test_watches: all checks passed\n");
  return 0;
}
