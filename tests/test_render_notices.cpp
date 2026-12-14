// On-screen status notices: formatted notices cut to their buffer, their order and age.
#include <cassert>
#include <cstdio>
#include <string>
#include <string_view>

#include "render/ui_frame.hpp"

using namespace gz;
using namespace gz::render;

namespace {

LogFrame tick() {
  LogFrame lf{};
  tick_notices(lf);
  return lf;
}

void clear_notices() {
  for (int i = 0; i < 200; ++i)
    (void)tick();
}

std::string_view text_of(const LogFrame& lf, usize i) { return lf.entries[i].text.data(); }

}  // namespace

int main() {
  clear_notices();
  // a formatted notice: what fits in 95 characters, then the log line's 48
  const std::string long_arg(120, 'y');
  post_noticef("%s!", long_arg.c_str());
  LogFrame lf = tick();
  assert(lf.count == 1 && text_of(lf, 0) == std::string(48, 'y'));
  post_noticef("%d %s", -42, "ok");
  post_noticef("");  // nothing
  post_noticef(nullptr);
  lf = tick();
  assert(lf.count == 2 && text_of(lf, 0) == "-42 ok" && text_of(lf, 1) == std::string(48, 'y'));
  assert(lf.entries[0].age_frames == 1 && lf.entries[1].age_frames == 2);
  // the newest first, four at most; each gone after 120 frames
  clear_notices();
  for (int i = 0; i < 6; ++i)
    post_noticef("n%d", i);
  lf = tick();
  assert(lf.count == 4 && text_of(lf, 0) == "n5" && text_of(lf, 3) == "n2");
  for (int i = 0; i < 118; ++i)
    (void)tick();
  lf = tick();
  assert(lf.count == 4 && lf.entries[0].age_frames == 120);
  post_notice("late", 0x123456u);
  lf = tick();
  assert(lf.count == 1 && text_of(lf, 0) == "late" && lf.entries[0].rgb == 0x123456u);
  clear_notices();

  std::puts("test_render_notices: all checks passed");
}
