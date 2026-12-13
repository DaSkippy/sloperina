#pragma once

#include <span>

#include "core/types.hpp"
#include "render/overlay3d.hpp"

// The world overlays without the GPU UI: the overlay list's lines and enemy health bars as solid
// rectangles of the picture, which the CPU path clears into it with a scissor each (no shaders, no
// font). Faces and labels need the GPU and aren't drawn this way.
namespace gz::render {

// A rectangle of the visible picture, 0..kCpuRectMax across and down, and its colour 0xRRGGBB. A
// side thinner than the dot size is widened to it when drawn (cpu_rect_on_screen).
struct CpuRect {
  u16 x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  u32 rgb = 0;
};

inline constexpr u16 kCpuRectMax = 65535;
inline constexpr usize kMaxLineRects = 3000;  // the lines' rectangles a frame
inline constexpr usize kMaxBarRects = 2048;   // the health bars'
inline constexpr i32 kMinDotPx = 2;           // the smallest dot, in texture pixels

// The list's lines, in its order, projected with its camera and cut to the picture: a line within
// about 19 degrees of level or upright is a staircase of a few long rectangles, a steeper one a row
// of dots. Stops when `out` is full; returns how many it filled. None without a camera or while the
// list's fade is under 1 (rectangles can't fade); the `hit` lines are left out while its hit_fade is
// under 1.
usize overlay_line_rects(const Overlay3DList& ov, std::span<CpuRect> out) noexcept;

// The list's enemy health bars: a dark back with the life left in green (red under a quarter), and
// "life/max" in seven-segment digits on a dark background over it, the bar's bottom at its point.
// A bar whose point is behind the camera or off the picture is left out; none without a camera or
// while the list's fade is under 1.
usize overlay_bar_rects(const Overlay3DList& ov, std::span<CpuRect> out) noexcept;

struct CpuRectPx {
  i32 x = 0, y = 0, w = 0, h = 0;
};

// `r` in pixels of a w x h area: each side at least `dot` pixels (widened about its middle), and
// kept inside the area.
CpuRectPx cpu_rect_on_screen(const CpuRect& r, i32 w, i32 h, i32 dot) noexcept;

}  // namespace gz::render
