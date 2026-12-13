#include "render/cpu_overlay.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

#include "core/math.hpp"
#include "core/string.hpp"

namespace gz::render {

namespace {

// Everything is laid out in pixels of a 1920x1080 picture.
constexpr f32 kRefW = 1920.0f;
constexpr f32 kRefH = 1080.0f;
constexpr f32 kNearW = 0.05f;  // metres ahead of the camera, or its near plane if farther

// --- rectangles ----------------------------------------------------------------------------------

// Where rectangles go, up to the span's end.
class RectSink {
 public:
  explicit RectSink(std::span<CpuRect> out) noexcept : out_(out) {}

  bool full() const noexcept { return n_ >= out_.size(); }
  usize count() const noexcept { return n_; }

  // The rectangle with corners (ax, ay) and (bx, by), in reference pixels.
  void add(f32 ax, f32 ay, f32 bx, f32 by, u32 rgb) noexcept {
    if (full())
      return;
    out_[n_++] = CpuRect{to_unit(std::min(ax, bx), kRefW), to_unit(std::min(ay, by), kRefH),
                         to_unit(std::max(ax, bx), kRefW), to_unit(std::max(ay, by), kRefH), rgb & 0xFFFFFFu};
  }

 private:
  static u16 to_unit(f32 v, f32 size) noexcept {
    v = v / size * static_cast<f32>(kCpuRectMax);
    return static_cast<u16>(std::clamp(v, 0.0f, static_cast<f32>(kCpuRectMax)));
  }

  std::span<CpuRect> out_;
  usize n_ = 0;
};

// --- lines ---------------------------------------------------------------------------------------

constexpr f32 kLineWidth = 2.0f;   // a staircase step at most, in reference pixels
constexpr f32 kStraight = 0.344f;  // tan 19 degrees: up to this slope a staircase takes fewer clears
constexpr f32 kDotSpacing = 6.0f;  // reference pixels between dots
constexpr int kMaxDotsPerLine = 2000;

// Cuts the line ca-cb (clip space) to where dist(c) >= 0; false if none of it is.
template <typename Dist>
bool clip_by(Vec4& ca, Vec4& cb, Dist dist) noexcept {
  const f32 da = dist(ca), db = dist(cb);
  if (da < 0.0f && db < 0.0f)
    return false;
  if (da < 0.0f || db < 0.0f) {
    const f32 t = da / (da - db);
    const Vec4 cut{ca.x + (cb.x - ca.x) * t, ca.y + (cb.y - ca.y) * t, ca.z + (cb.z - ca.z) * t,
                   ca.w + (cb.w - ca.w) * t};
    (da < 0.0f ? ca : cb) = cut;
  }
  return true;
}

// Cuts the line (x0, y0)-(x1, y1) to the reference picture (Liang-Barsky); false if it's all outside.
bool clip_to_picture(f32& x0, f32& y0, f32& x1, f32& y1) noexcept {
  const f32 dx = x1 - x0, dy = y1 - y0;
  const std::array<f32, 4> p = {-dx, dx, -dy, dy};
  const std::array<f32, 4> q = {x0, kRefW - x0, y0, kRefH - y0};
  f32 t0 = 0.0f, t1 = 1.0f;
  for (usize i = 0; i < 4; ++i) {
    if (p[i] == 0.0f) {
      if (q[i] < 0.0f)
        return false;
      continue;
    }
    const f32 r = q[i] / p[i];
    if (p[i] < 0.0f) {
      if (r > t1)
        return false;
      t0 = std::max(t0, r);
    } else {
      if (r < t0)
        return false;
      t1 = std::min(t1, r);
    }
  }
  x1 = x0 + t1 * dx;
  y1 = y0 + t1 * dy;
  x0 += t0 * dx;
  y0 += t0 * dy;
  return true;
}

// A line on the picture: near level or upright, a staircase of long rectangles; otherwise dots.
void add_line(RectSink& out, f32 x0, f32 y0, f32 x1, f32 y1, u32 rgb) noexcept {
  const f32 dx = x1 - x0, dy = y1 - y0;
  const bool level = std::abs(dx) >= std::abs(dy);
  const f32 major = level ? std::abs(dx) : std::abs(dy), minor = level ? std::abs(dy) : std::abs(dx);
  if (minor <= major * kStraight) {
    // pieces along the main direction, each at most kLineWidth off the next
    const int pieces = static_cast<int>(minor / kLineWidth) + 1;
    for (int i = 0; i < pieces && !out.full(); ++i) {
      const f32 ta = static_cast<f32>(i) / static_cast<f32>(pieces);
      const f32 tb = static_cast<f32>(i + 1) / static_cast<f32>(pieces);
      const f32 mid = (ta + tb) / 2.0f;
      if (level)
        out.add(x0 + dx * ta, y0 + dy * mid, x0 + dx * tb, y0 + dy * mid, rgb);
      else
        out.add(x0 + dx * mid, y0 + dy * ta, x0 + dx * mid, y0 + dy * tb, rgb);
    }
    return;
  }
  const int steps = std::min(static_cast<int>(major / kDotSpacing), kMaxDotsPerLine);
  for (int i = 0; i <= steps && !out.full(); ++i) {
    const f32 t = steps ? static_cast<f32>(i) / static_cast<f32>(steps) : 0.0f;
    const f32 x = x0 + dx * t, y = y0 + dy * t;
    out.add(x, y, x, y, rgb);
  }
}

// --- enemy health ----------------------------------------------------------------------------------

constexpr f32 kBarW = 120.0f;
constexpr f32 kBarH = 10.0f;
constexpr f32 kBarBorder = 2.0f;
constexpr f32 kLowLife = 0.25f;  // below this share of the most the fill is red
constexpr f32 kDigitW = 10.0f;
constexpr f32 kDigitH = 18.0f;
constexpr f32 kStroke = 3.0f;  // a segment's thickness
constexpr f32 kCharGap = 4.0f;
constexpr f32 kTextGap = 6.0f;  // between the text and the bar
constexpr f32 kTextPad = 3.0f;  // the text's background reaches this far round it

constexpr u32 kBarBack = 0x0D0D0Du;  // the bar's back and the text's background
constexpr u32 kBarFill = 0x4DD94Du;  // green: life left
constexpr u32 kBarLow = 0xFF4747u;   // red: under a quarter left
constexpr u32 kBarText = 0xFFFFFFu;

// A bar's rectangle: none when it has no width or height.
void add_box(RectSink& out, f32 x0, f32 y0, f32 x1, f32 y1, u32 rgb) noexcept {
  if (x1 > x0 && y1 > y0)
    out.add(x0, y0, x1, y1, rgb);
}

// Segments a b c d e f g as bits 0..6.
constexpr std::array<u8, 10> kDigitSegments = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};

void add_digit(RectSink& out, f32 x, f32 y, int digit) noexcept {
  const u8 s = kDigitSegments[static_cast<usize>(digit)];
  constexpr f32 w = kDigitW, h = kDigitH, t = kStroke, mid = kDigitH / 2.0f;
  if (s & 0x01) add_box(out, x, y, x + w, y + t, kBarText);                            // a
  if (s & 0x02) add_box(out, x + w - t, y, x + w, y + mid, kBarText);                  // b
  if (s & 0x04) add_box(out, x + w - t, y + mid, x + w, y + h, kBarText);              // c
  if (s & 0x08) add_box(out, x, y + h - t, x + w, y + h, kBarText);                    // d
  if (s & 0x10) add_box(out, x, y + mid, x + t, y + h, kBarText);                      // e
  if (s & 0x20) add_box(out, x, y, x + t, y + mid, kBarText);                          // f
  if (s & 0x40) add_box(out, x, y + mid - t / 2.0f, x + w, y + mid + t / 2.0f, kBarText);  // g
}

// A slash: a staircase of small squares from bottom left to top right.
void add_slash(RectSink& out, f32 x, f32 y) noexcept {
  constexpr int kSteps = 4;
  for (int i = 0; i < kSteps; ++i) {
    const f32 sx = x + static_cast<f32>(i) * (kDigitW - kStroke) / (kSteps - 1);
    const f32 sy = y + kDigitH - static_cast<f32>(i + 1) * kDigitH / kSteps;
    add_box(out, sx, sy, sx + kStroke, sy + kDigitH / kSteps, kBarText);
  }
}

f32 text_width(std::string_view s) noexcept {
  return s.empty() ? 0.0f : static_cast<f32>(s.size()) * (kDigitW + kCharGap) - kCharGap;
}

// Digits and '/' laid out from x.
void add_text(RectSink& out, f32 x, f32 y, std::string_view s) noexcept {
  for (const char c : s) {
    if (c >= '0' && c <= '9')
      add_digit(out, x, y, c - '0');
    else if (c == '/')
      add_slash(out, x, y);
    x += kDigitW + kCharGap;
  }
}

void add_bar(RectSink& out, const Mat44& vp, const OverlayBar& bar) noexcept {
  const Vec4 c = vp.mul({bar.world_pos.x, bar.world_pos.y, bar.world_pos.z, 1.0f});
  if (c.w < kNearW)
    return;
  const f32 sx = c.x / c.w * 0.5f + 0.5f, sy = 0.5f - c.y / c.w * 0.5f;
  if (sx < 0.0f || sx > 1.0f || sy < 0.0f || sy > 1.0f)
    return;
  const f32 cx = sx * kRefW, bottom = sy * kRefH;

  // the bar, its bottom at the point
  const f32 bx0 = cx - kBarW / 2.0f, by0 = bottom - kBarH;
  const f32 share = bar.max_hp > 0 ? std::clamp(static_cast<f32>(bar.hp) / static_cast<f32>(bar.max_hp), 0.0f, 1.0f)
                                   : 0.0f;
  add_box(out, bx0 - kBarBorder, by0 - kBarBorder, bx0 + kBarW + kBarBorder, bottom + kBarBorder, kBarBack);
  add_box(out, bx0, by0, bx0 + kBarW * share, bottom, share < kLowLife ? kBarLow : kBarFill);

  // "life/max" over it, on a dark background
  FixedString<24> text;
  text.cat(bar.hp, '/', bar.max_hp);
  const f32 tw = text_width(text.view());
  const f32 tx = cx - tw / 2.0f, ty = by0 - kBarBorder - kTextGap - kDigitH;
  add_box(out, tx - kTextPad, ty - kTextPad, tx + tw + kTextPad, ty + kDigitH + kTextPad, kBarBack);
  add_text(out, tx, ty, text.view());
}

// Rectangles have no alpha: the list is drawn only with its camera and at full strength, nothing of
// it while it fades.
bool shown(const Overlay3DList& ov) noexcept { return ov.has_camera && ov.fade >= 1.0f; }

}  // namespace

usize overlay_line_rects(const Overlay3DList& ov, std::span<CpuRect> out) noexcept {
  RectSink sink(out);
  if (!shown(ov))
    return 0;
  for (const OverlayLine& ln : ov.lines) {
    if (sink.full())
      break;
    if (ln.hit && ov.hit_fade < 1.0f)
      continue;
    Vec4 ca = ov.view_proj.mul({ln.a.x, ln.a.y, ln.a.z, 1.0f});
    Vec4 cb = ov.view_proj.mul({ln.b.x, ln.b.y, ln.b.z, 1.0f});
    // kNearW ahead of the camera and the near plane (depth 0), whichever is farther
    if (!clip_by(ca, cb, [](const Vec4& c) noexcept { return c.w - kNearW; }) ||
        !clip_by(ca, cb, [](const Vec4& c) noexcept { return c.z; }))
      continue;
    f32 x0 = (ca.x / ca.w * 0.5f + 0.5f) * kRefW, y0 = (0.5f - ca.y / ca.w * 0.5f) * kRefH;
    f32 x1 = (cb.x / cb.w * 0.5f + 0.5f) * kRefW, y1 = (0.5f - cb.y / cb.w * 0.5f) * kRefH;
    if (clip_to_picture(x0, y0, x1, y1))
      add_line(sink, x0, y0, x1, y1, ln.rgba);
  }
  return sink.count();
}

usize overlay_bar_rects(const Overlay3DList& ov, std::span<CpuRect> out) noexcept {
  RectSink sink(out);
  if (!shown(ov))
    return 0;
  for (const OverlayBar& bar : ov.bars)
    add_bar(sink, ov.view_proj, bar);
  return sink.count();
}

CpuRectPx cpu_rect_on_screen(const CpuRect& r, i32 w, i32 h, i32 dot) noexcept {
  const auto px = [](u16 v, i32 size) noexcept {
    return static_cast<i32>(static_cast<i64>(v) * size / kCpuRectMax);
  };
  i32 x = px(r.x0, w), x1 = px(r.x1, w), y = px(r.y0, h), y1 = px(r.y1, h);
  i32 rw = x1 - x, rh = y1 - y;
  if (rw < dot) {
    x = (x + x1 - dot) / 2;
    rw = dot;
  }
  if (rh < dot) {
    y = (y + y1 - dot) / 2;
    rh = dot;
  }
  x = x < 0 ? 0 : x + rw > w ? w - rw : x;
  y = y < 0 ? 0 : y + rh > h ? h - rh : y;
  return {x, y, rw, rh};
}

}  // namespace gz::render
