// The overlay builder's shapes and the projections: ring sizes, a box's edges, which lines count as
// on the picture, the near end of a clipped line, and Link's box on the picture.
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>

#include "render/overlay3d.hpp"

using namespace gz;
using namespace gz::render;

namespace {

Mat44 perspective() {  // x and y over the distance ahead (w = z, depth = z)
  Mat44 m{};
  m.m[3][2] = 1.0f;
  m.m[3][3] = 0.0f;
  return m;
}

usize ring_lines(u32 segments) {
  static Overlay3DList list{};
  list.clear();
  Overlay3D ov(list);
  ov.set_camera(perspective());
  ov.ring({0.0f, 0.0f, 10.0f}, 1.0f, segments, 0xFFFFFFFFu);
  return ov.line_count();
}

u32 bits(f32 v) { return std::bit_cast<u32>(v); }

// x0, y0, x1, y1 as these bits
bool box_is(const OverlayLinkBox& b, const std::array<u32, 4>& want) {
  return bits(b.x0) == want[0] && bits(b.y0) == want[1] && bits(b.x1) == want[2] && bits(b.y1) == want[3];
}

}  // namespace

int main() {
  // a ring has 3 to 64 sides
  assert(ring_lines(0) == 3 && ring_lines(2) == 3 && ring_lines(3) == 3 && ring_lines(16) == 16);
  assert(ring_lines(64) == 64 && ring_lines(65) == 64 && ring_lines(0xFFFFFFFFu) == 64);

  // a box's twelve edges, each where the picture sees it
  {
    static Overlay3DList list{};
    list.clear();
    Overlay3D ov(list);
    ov.set_camera(perspective());
    ov.box({-1.0f, -1.0f, 4.0f}, {1.0f, 1.0f, 6.0f}, 0xFF00FF00u);
    assert(ov.line_count() == 12);
    const std::array<std::array<f32, 6>, 12> kEdges = {{
        {-1, -1, 4, 1, -1, 4}, {1, -1, 4, 1, -1, 6}, {1, -1, 6, -1, -1, 6}, {-1, -1, 6, -1, -1, 4},
        {-1, 1, 4, 1, 1, 4},   {1, 1, 4, 1, 1, 6},   {1, 1, 6, -1, 1, 6},   {-1, 1, 6, -1, 1, 4},
        {-1, -1, 4, -1, 1, 4}, {1, -1, 4, 1, 1, 4},  {1, -1, 6, 1, 1, 6},   {-1, -1, 6, -1, 1, 6},
    }};
    for (usize i = 0; i < kEdges.size(); ++i) {
      const OverlayLine& l = list.lines[i];
      const auto& e = kEdges[i];
      assert(l.a.x == e[0] && l.a.y == e[1] && l.a.z == e[2] && l.b.x == e[3] && l.b.y == e[4] && l.b.z == e[5]);
    }
  }

  // which lines are on the picture
  const Mat44 pv = perspective();
  assert(line_on_picture(pv, {0, 0, 1}, {0.5f, 0.5f, 1}));
  assert(line_on_picture(pv, {-5, 0, 1}, {5, 0, 1}));     // through it
  assert(!line_on_picture(pv, {2, 0, 1}, {3, 0, 1}));     // to the right
  assert(!line_on_picture(pv, {-3, 2, 1}, {3, 2, 1}));    // above, level
  assert(!line_on_picture(pv, {2, -3, 1}, {5, 0, 1}));    // crosses the corner outside
  assert(line_on_picture(pv, {1.5f, -0.5f, 1}, {0.5f, 1.5f, 1}));  // cuts the corner inside
  assert(!line_on_picture(pv, {0, 0, -1}, {0, 0, -2}));   // behind
  assert(line_on_picture(pv, {0, 0, -1}, {0, 0, 2}));     // from behind to ahead
  assert(line_on_picture(pv, {1, 0, 1}, {1, 1, 1}));      // along the edge
  constexpr f32 kNan = std::numeric_limits<f32>::quiet_NaN();
  assert(line_on_picture(pv, {kNan, 0, 1}, {0, 0, 1}));  // a NaN end: no edge rules it out

  // the nearer end's distance ahead
  const auto pl = clip_and_project_line(pv, {0, 0, 3}, {0, 0, 2}, 100, 100);
  assert(pl && pl->near == 2.0f);
  const auto pl2 = clip_and_project_line(pv, {0, 0, 2}, {0, 0, 3}, 100, 100);
  assert(pl2 && pl2->near == 2.0f);
  const auto pl3 = clip_and_project_line(pv, {0, 0, -1}, {0, 0, 3}, 100, 100);
  assert(pl3 && pl3->near == 0.05f);
  const auto pl4 = clip_and_project_line(pv, {0, 0, kNan}, {0, 0, 3}, 100, 100);
  assert(pl4 && pl4->near == 3.0f);  // a NaN distance is not the nearer

  // Link's box: round his feet, square to the camera
  const auto ahead = link_box_on_picture(pv, {0, 0, 5}, 0.5f, 1.8f);
  assert(ahead && box_is(*ahead, {0x3ee38e39, 0x3e99999a, 0x3f0e38e4, 0x3efe2360}));
  assert(bits(ahead->front[0]) == 0 && bits(ahead->front[1]) == 0x80000000 && ahead->front[2] == 1.0f);
  assert(bits(ahead->back[0]) == 0 && bits(ahead->back[1]) == 0x80000000 && ahead->back[2] == 1.0f);
  assert(bits(ahead->ground[0]) == 0 && bits(ahead->ground[1]) == 0 && ahead->ground[2] == 1.0f);
  const auto left = link_box_on_picture(pv, {-4, -1, 5}, 0.5f, 1.8f);  // cut at the left edge
  assert(left && box_is(*left, {0x00000000, 0x3ed27d28, 0x3e3a2e8c, 0x3f1b4e82}));
  const auto close = link_box_on_picture(pv, {0, -1, 0.6f}, 0.5f, 1.8f);  // the whole picture
  assert(close && box_is(*close, {0x00000000, 0x00000000, 0x3f800000, 0x3f800000}));
  assert(!link_box_on_picture(pv, {20, 0, 5}, 0.5f, 1.8f));   // off the picture
  assert(!link_box_on_picture(pv, {0, 0, -5}, 0.5f, 1.8f));   // behind
  assert(!link_box_on_picture(pv, {kNan, 0, 5}, 0.5f, 1.8f));
  std::puts("test_render_overlay3d: all checks passed");
}
