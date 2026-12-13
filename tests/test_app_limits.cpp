// The app's limits at their edges: how long a fired command stays held (by BindManager::fire and by
// the remote control's fire, held or not), and how much of a long settings.ini is read.
#include <cassert>
#include <cstdio>
#include <string>

#include "app/binds.hpp"
#include "app/remote.hpp"
#include "app/settings.hpp"
#include "fakes/fake_fs.hpp"
#include "platform/input.hpp"

using namespace gz;
using namespace gz::app;

namespace {

// Frames the command reads as active from now, with nothing held.
u32 frames_active(Command cmd) {
  u32 n = 0;
  while (binds().active(cmd)) {
    binds().update(0);
    ++n;
    assert(n < 0x20000);
  }
  return n;
}

void test_bind_fire() {
  binds().reset_defaults();
  binds().update(0);
  for (const u32 hold : {0u, 1u, 5u, 0xFFFDu, 0xFFFEu, 0xFFFFu, 0x10000u, 100000u, 0xFFFFFFFFu}) {
    binds().fire(Command::Ragdoll, hold);
    const u32 want = 1 + (hold < 0xFFFEu ? hold : 0xFFFEu);
    assert(frames_active(Command::Ragdoll) == want);
  }
  binds().fire(Command::Count, 5);  // not a command: nothing
  for (const CommandMeta& meta : kCommandMeta)
    assert(!binds().active(meta.id));
}

std::string reply(std::string_view line) {
  std::array<char, 512> buf{};
  StringSink out(buf);
  (void)remote_controller().dispatch_line(line, out);
  return std::string(out.view());
}

void test_remote_fire() {
  test::FakeFileSystem fs;
  assert(fs.mount());
  platform::InputArbitrator arb;
  core_settings().remote_control = true;
  auto& rc = remote_controller();
  binds().reset_defaults();

  // Not held: at once, held as long as BindManager::fire allows.
  rc.tick(fs, arb, false);
  for (const i32 hold : {0, 7, 60000, 65533, 65534, 65535, 70000, 2000000000}) {
    const std::string line = "fire savepos " + std::to_string(hold);
    assert(reply(line) == "fire savepos\n");
    const u32 want = 1 + (static_cast<u32>(hold) < 0xFFFEu ? static_cast<u32>(hold) : 0xFFFEu);
    assert(frames_active(Command::SavePos) == want);
  }

  // Held: on the first frame let through, for at most 60000 frames more.
  for (const i32 hold : {0, 7, 59999, 60000, 60001, 65535, 70000, 2000000000}) {
    rc.tick(fs, arb, true);
    const std::string line = "fire loadpos " + std::to_string(hold);
    assert(reply(line) == "fire loadpos\n");
    assert(!binds().active(Command::LoadPos));
    rc.tick(fs, arb, false);
    const u32 want = 1 + static_cast<u32>(hold < 60000 ? hold : 60000);
    assert(frames_active(Command::LoadPos) == want);
  }
  assert(reply("fire loadpos -1") == "err: fire: a number of frames to hold it\n");
  core_settings().remote_control = false;
}

void put(test::FakeFileSystem& fs, std::string_view path, std::string_view text) {
  assert(fs.write_file(path, {reinterpret_cast<const u8*>(text.data()), text.size()}).has_value());
}

// settings.ini of `filler` bytes of comment lines, then `line` and a newline.
std::string ini_with_line_at(usize filler, std::string_view line) {
  std::string text;
  while (text.size() + 64 + 2 <= filler)
    text += "#" + std::string(62, '-') + "\n";
  text += "#" + std::string(filler - text.size() - 2, '-') + "\n";
  assert(text.size() == filler);
  text += line;
  text += "\n";
  return text;
}

i32 opacity_after_loading(std::string_view text) {
  test::FakeFileSystem fs;
  put(fs, kSettingsPath, text);
  core_settings().menu_opacity = 30;
  assert(load_settings(fs).has_value());
  return core_settings().menu_opacity;
}

void test_long_file() {
  // The first 4095 bytes are read: a line ending at byte 4095 whole, one a byte longer cut short.
  assert(opacity_after_loading(ini_with_line_at(4095 - 10, "opacity=50")) == 50);
  assert(opacity_after_loading(ini_with_line_at(4095 - 10, "opacity=100")) == 10);
  assert(opacity_after_loading(ini_with_line_at(4095 - 9, "opacity=70")) == 0);
  assert(opacity_after_loading(ini_with_line_at(4095 - 8, "opacity=70")) == 0);
  assert(opacity_after_loading(ini_with_line_at(4095 - 7, "opacity=70")) == 30);
  assert(opacity_after_loading(ini_with_line_at(5000, "opacity=70")) == 30);
  assert(opacity_after_loading(ini_with_line_at(100, "opacity=70")) == 70);
  assert(opacity_after_loading("") == 30);
  core_settings().menu_opacity = 100;
}

}  // namespace

int main() {
  test_bind_fire();
  test_remote_fire();
  test_long_file();
  std::printf("test_app_limits: ok\n");
  return 0;
}
