// gz's CPU panels and the notices: formatted notices cut to their buffer, their order and age, the
// input display's stick numbers, the panel scale's limits and gz's pixel scale.
#include <array>
#include <cassert>
#include <cstdio>
#include <string>
#include <string_view>

#include "render/cpu_ui.hpp"
#include "render/nvn_types.hpp"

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

std::string row_text(const TextPanel& p, usize row) {
  std::string s;
  for (usize c = 0; c < p.cols; ++c)
    s.push_back(p.cells[row * kPanelCols + c].ch ? static_cast<char>(p.cells[row * kPanelCols + c].ch) : '.');
  return s;
}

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

  // the input display's sticks: -100..100 in four places each
  InputDisplayFrame in{};
  in.visible = in.show_lstick = in.show_rstick = true;
  in.lx = 32767;
  in.ly = -32767;
  in.rx = -32768;
  in.ry = 0;
  TextPanel p{};
  gz_input_panel(in, 2, p);
  assert(p.visible && row_text(p, 0) == " 100 -100.-100    0\x7F");
  in.show_rstick = false;
  in.lx = 2000000;  // past the stick's range: the filler covers the last digit
  in.ly = -400000;
  gz_input_panel(in, 2, p);
  assert(row_text(p, 0) == "6103 -122\x7F");

  // the panel's scale: whole, or sixteenths, 1x to 4x, as large as the buffer holds
  static std::array<u8, 1 << 20> buf{};
  TextPanel small{};
  small.clear();
  small.visible = true;
  small.put_text(0, 0, "x");
  for (const auto& [scale, want] : std::to_array<std::pair<i32, i32>>(
           {{0, 1}, {1, 1}, {3, 3}, {4, 4}, {5, 4}, {15, 4}, {16, 1}, {40, 2}, {64, 4}, {200, 4}, {-5, 1}})) {
    small.scale = scale;
    const RasterSize sz = rasterize_panel(small, kNvnFmtRgba8, buf.data(), buf.size());
    assert(sz.w == 18 * 8 * want && sz.h == 18 * want);
  }
  small.scale = 4;
  const RasterSize fit = rasterize_panel(small, kNvnFmtRgba8, buf.data(), 18 * 8 * 3 * 18 * 3 * 4);
  assert(fit.w == 18 * 8 * 3);
  const RasterSize none = rasterize_panel(small, kNvnFmtRgba8, buf.data(), 100);
  assert(none.w == 0 && none.h == 0);

  // gz's pixel scale: 1..3
  assert(gz_auto_scale(-720) == 1 && gz_auto_scale(0) == 1 && gz_auto_scale(359) == 1 && gz_auto_scale(360) == 1);
  assert(gz_auto_scale(1079) == 2 && gz_auto_scale(1080) == 3 && gz_auto_scale(4320) == 3);
  std::puts("test_render_notices: all checks passed");
}
