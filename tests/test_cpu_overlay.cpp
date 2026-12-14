// The world overlays without the GPU UI: the overlay list's lines and health bars as rectangles.
#include <array>
#include <cassert>
#include <cstdio>
#include <span>

#include "render/cpu_overlay.hpp"
#include "render/overlay3d.hpp"

using namespace gz;
using namespace gz::render;

int main() {
  static Overlay3DList ol{};
  Mat44 pv{};  // x and y over the distance ahead (w = z, depth = z)
  pv.m[3][2] = 1.0f;
  pv.m[3][3] = 0.0f;
  std::array<CpuRect, 200> rects{};
  // a fresh list with the camera, `draw` drawing on it, shown in full
  const auto list_of = [&](auto draw) -> const Overlay3DList& {
    ol.clear();
    Overlay3D o(ol);
    o.set_camera(pv);
    draw(o);
    o.set_hit(false);
    ol.fade = 1.0f;
    ol.hit_fade = 1.0f;
    return ol;
  };
  ol.clear();
  assert(overlay_line_rects(ol, rects) == 0);  // no camera: nothing
  // level, a quarter of the picture each way from the middle: one long rectangle
  list_of([](Overlay3D& o) { o.line({-0.5f, 0.0f, 1.0f}, {0.5f, 0.0f, 1.0f}, 0xFF4DDBFFu); });
  assert(overlay_line_rects(ol, rects) == 1);
  assert(rects[0].x0 == 16383 && rects[0].x1 == 49151 && rects[0].y0 == 32767 && rects[0].y1 == 32767);
  assert(rects[0].rgb == 0x4DDBFFu);
  // half the picture high and 192 pixels across: steeper than 19 degrees, so a dot every 6 pixels down
  list_of([](Overlay3D& o) { o.line({0.0f, -0.5f, 1.0f}, {0.2f, 0.5f, 1.0f}, 0xFFFFFFFFu); });
  assert(overlay_line_rects(ol, rects) == 91);
  assert(rects[0].x0 == rects[0].x1 && rects[90].y0 == rects[90].y1);
  // 20 pixels across and 4 down: a staircase of three steps
  list_of([](Overlay3D& o) { o.line({0.0f, 0.0f, 1.0f}, {20.0f / 960.0f, -4.0f / 540.0f, 1.0f}, 0xFFFFFFFFu); });
  assert(overlay_line_rects(ol, rects) == 3);
  // half behind the camera: cut where it's 0.05 ahead; then off the picture, to its edge
  list_of([](Overlay3D& o) {
    o.line({0.0f, 0.0f, -1.0f}, {0.0f, 0.0f, 1.0f}, 0xFFFFFFFFu);
    o.line({0.0f, 0.0f, 1.0f}, {3.0f, 0.0f, 1.0f}, 0xFFFFFFFFu);
  });
  assert(overlay_line_rects(ol, rects) == 2);
  assert(rects[1].x0 == 32767 && rects[1].x1 == kCpuRectMax);
  // a full span stops there
  assert(overlay_line_rects(ol, std::span(rects).first(1)) == 1);

  // a bar at the middle, 3 of 12: its back, the fill (a quarter: still green), the text's
  // background and "3/12" (5 + 4 + 2 + 5 segments)
  OverlayBar hp{};
  hp.world_pos = {0.0f, 0.0f, 1.0f};
  hp.hp = 3;
  hp.max_hp = 12;
  list_of([&](Overlay3D& o) { o.bar(hp); });
  assert(overlay_bar_rects(ol, rects) == 19);
  assert(rects[0].rgb == 0x0D0D0Du && rects[1].rgb == 0x4DD94Du && rects[2].rgb == 0x0D0D0Du);
  assert(rects[1].x0 == static_cast<u16>(900.0f / 1920.0f * 65535.0f) && rects[1].y1 == 32767);
  list_of([&](Overlay3D& o) {
    OverlayBar b = hp;
    b.hp = 2;  // under a quarter: red
    o.bar(b);
    b.world_pos = {3.0f, 0.0f, 1.0f};  // off the picture: none
    o.bar(b);
    b.world_pos = {0.0f, 0.0f, -1.0f};  // behind the camera: none
    o.bar(b);
  });
  assert(overlay_bar_rects(ol, rects) == 3 + 5 + 4 + 2 + 5);
  assert(rects[1].rgb == 0xFF4747u);
  list_of([&](Overlay3D& o) {
    OverlayBar b = hp;
    b.hp = 0;  // no fill
    o.bar(b);
  });
  assert(overlay_bar_rects(ol, rects) == 2 + 6 + 4 + 2 + 5);

  // fading: nothing at all while the list fades (out over the pause screen, or back in), and no hit
  // lines while only the hitboxes fade (paused on the item wheel)
  list_of([&](Overlay3D& o) {
    o.line({-0.5f, 0.0f, 1.0f}, {0.5f, 0.0f, 1.0f}, 0xFFFFFFFFu);
    o.set_hit(true);
    o.line({-0.5f, 0.2f, 1.0f}, {0.5f, 0.2f, 1.0f}, 0xFF0000FFu);
    o.set_hit(false);
    o.bar(hp);
  });
  assert(overlay_line_rects(ol, rects) == 2 && overlay_bar_rects(ol, rects) == 19);
  ol.hit_fade = 0.5f;
  assert(overlay_line_rects(ol, rects) == 1 && rects[0].rgb == 0xFFFFFFu);
  assert(overlay_bar_rects(ol, rects) == 19);
  ol.hit_fade = 0.0f;
  assert(overlay_line_rects(ol, rects) == 1);
  ol.hit_fade = 1.0f;
  ol.fade = 0.95f;
  assert(overlay_line_rects(ol, rects) == 0 && overlay_bar_rects(ol, rects) == 0);
  ol.fade = 0.0f;
  assert(overlay_line_rects(ol, rects) == 0 && overlay_bar_rects(ol, rects) == 0);

  // on screen: a dot widened to `dot` about its middle, kept inside the area
  const CpuRectPx mid = cpu_rect_on_screen(CpuRect{32767, 32767, 32767, 32767, 0}, 1920, 1080, 3);
  assert(mid.x == 957 && mid.w == 3 && mid.y == 537 && mid.h == 3);
  const CpuRectPx corner = cpu_rect_on_screen(CpuRect{kCpuRectMax, 0, kCpuRectMax, 0, 0}, 1920, 1080, 3);
  assert(corner.x == 1917 && corner.y == 0);
  const CpuRectPx wide = cpu_rect_on_screen(CpuRect{0, 0, kCpuRectMax, 100, 0}, 1920, 1080, 2);
  assert(wide.x == 0 && wide.w == 1920 && wide.h == 2);

  std::printf("test_cpu_overlay: all checks passed\n");
  return 0;
}
