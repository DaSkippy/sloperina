// The GPU menu's layout (src/render/gpu/gpu_menu.cpp, linked on its own): the rows that fit, and every
// draw call the menu and the control guide make for a real menu panel, against tests/golden/gpu_menu.txt.
// The drawing primitives below only record their calls; with no game font loaded, text has the host
// font's metrics. GZ_GOLDEN_WRITE=1 writes the golden file from this build instead of comparing, and the
// suite then fails, so that a write run is never taken for a pass.
#include <algorithm>
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

#include "app/binds.hpp"
#include "app/ui/builder.hpp"
#include "app/ui/menu.hpp"
#include "render/ui_frame.hpp"
#include "render/gpu/gpu_context.hpp"

using namespace gz;
using namespace gz::render;

namespace {

std::string g_calls;

void rec(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void rec(const char* fmt, ...) {
  char line[256];
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(line, sizeof line, fmt, ap);
  va_end(ap);
  g_calls += line;
  g_calls += '\n';
}

unsigned rgba(GpuColor c) {
  return static_cast<unsigned>(c.r * 255.0f + 0.5f) << 24 | static_cast<unsigned>(c.g * 255.0f + 0.5f) << 16 |
         static_cast<unsigned>(c.b * 255.0f + 0.5f) << 8 | static_cast<unsigned>(c.a * 255.0f + 0.5f);
}

}  // namespace

// The drawing primitives gpu_menu.cpp calls, recorded.
namespace gz::render::gpu {
// A glyph drawn: as a monospaced font, half its height wide.
i32 push_glyph(FontFace face, u32 cp, i32 px, f32 x, f32 y, GpuColor c) noexcept {
  rec("glyph %d U+%04X %d %.2f %.2f %08x", static_cast<int>(face), cp, px, x, y, rgba(c));
  return px / 2;
}
void draw_gz_cross(bool b, i32 n, f32 x, f32 y, GpuColor c) noexcept {
  rec("cross %d %d %.2f %.2f %08x", b, n, x, y, rgba(c));
}
void push_game_pic(GamePic p, f32 x, f32 y, f32 w, f32 h, const std::array<f32, 4>&, GpuColor c) noexcept {
  rec("pic %d %.2f %.2f %.2f %.2f %08x", static_cast<int>(p), x, y, w, h, rgba(c));
}
bool game_pic_ready(GamePic) noexcept { return false; }
void set_quad_scale(f32 a, f32 b, f32 c) noexcept { rec("scale %.3f %.3f %.3f", a, b, c); }
void draw_gz_chevron(i32 dir, f32 x, f32 y, f32 s, GpuColor c) noexcept {
  rec("chevron %d %.2f %.2f %.2f %08x", dir, x, y, s, rgba(c));
}
void draw_gz_checkbox(f32 x, f32 y, i32 s, bool on, GpuColor c) noexcept {
  rec("checkbox %.2f %.2f %d %d %08x", x, y, s, on, rgba(c));
}
bool icon_is_uploaded(i32) noexcept { return false; }
void draw_gz_boxed_icon(u8 icon, f32 x, f32 y, f32 w, f32 h, GpuColor c) noexcept {
  rec("boxed %d %.2f %.2f %.2f %.2f %08x", icon, x, y, w, h, rgba(c));
}
void push_game_pic_mapped(GamePic p, f32 x, f32 y, f32 w, f32 h, const std::array<f32, 4>&, GpuColor c, GpuColor d, f32 t) noexcept {
  rec("picmap %d %.2f %.2f %.2f %.2f %08x %08x %.2f", static_cast<int>(p), x, y, w, h, rgba(c), rgba(d), t);
}
void draw_gz_centred_glyph(u32 cp, i32 px, f32 x, f32 y, GpuColor c) noexcept {
  rec("cglyph U+%04X %d %.2f %.2f %08x", cp, px, x, y, rgba(c));
}
void draw_band(f32 x, f32 y, f32 w, f32 h, f32 fl, f32 fr, f32 ft, f32 fb, f32 a) noexcept {
  rec("band %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f", x, y, w, h, fl, fr, ft, fb, a);
}
Quad make_quad(f32 x, f32 y, f32 w, f32 h, GpuColor c) noexcept {
  rec("make_quad %.2f %.2f %.2f %.2f %08x", x, y, w, h, rgba(c));
  return Quad{};
}
void push_quad(const Quad&) noexcept { rec("quad"); }
void push_rect_alphas(f32 x, f32 y, f32 w, f32 h, u32 rgb, const std::array<f32, 4>& a) noexcept {
  rec("rect_alphas %.2f %.2f %.2f %.2f %06x %.2f %.2f %.2f %.2f", x, y, w, h, rgb, a[0], a[1], a[2], a[3]);
}
// Text as a monospaced font: each byte half the height wide.
f32 measure_text(std::string_view text, FontFace, i32 px) noexcept {
  return static_cast<f32>(text.size()) * static_cast<f32>(px / 2);
}
f32 push_run(f32 x, f32 y, std::string_view text, FontFace face, i32 px, GpuColor c) noexcept {
  rec("run %d %d %.2f %.2f %08x \"%.*s\"", static_cast<int>(face), px, x, y, rgba(c), static_cast<int>(text.size()),
      text.data());
  return measure_text(text, face, px);
}
void push_rect(f32 x, f32 y, f32 w, f32 h, GpuColor c) noexcept {
  rec("rect %.2f %.2f %.2f %.2f %08x", x, y, w, h, rgba(c));
}
}  // namespace gz::render::gpu

namespace {

void check_golden(const std::string& got) {
  const char* path = "tests/golden/gpu_menu.txt";
  if (const char* w = std::getenv("GZ_GOLDEN_WRITE"); w && w[0] == '1') {
    std::ofstream(path) << got;
    std::printf("test_gpu_menu: GZ_GOLDEN_WRITE is set: wrote %s, compared nothing; failing\n", path);
    std::exit(1);
  }
  std::ifstream in(path);
  assert(in && "tests/golden/gpu_menu.txt missing (run from the repository's top)");
  std::stringstream want;
  want << in.rdbuf();
  if (want.str() == got)
    return;
  std::istringstream a(want.str()), b(got);
  std::string la, lb;
  for (int n = 1;; ++n) {
    const bool ha = static_cast<bool>(std::getline(a, la)), hb = static_cast<bool>(std::getline(b, lb));
    if (!ha && !hb)
      break;
    if (!ha || !hb || la != lb) {
      std::fprintf(stderr, "%s:%d: want \"%s\"\n%*s got  \"%s\"\n", path, n, ha ? la.c_str() : "(end)",
                   static_cast<int>(std::string(path).size()) + 3, "", hb ? lb.c_str() : "(end)");
      break;
    }
  }
  assert(false && "GPU menu draw calls differ from the golden file");
}

void test_rows_for() {
  // 1080p and 720p at each menu size, a short screen (at least 6), a tall one (at most 26).
  std::string got;
  for (const i32 h : {1080, 720})
    for (const f32 fp : {2.0f, 2.5f, 3.0f})
      got += std::to_string(gpu::menu_rows_for(h, fp)) + " ";
  rec("rows_for %s", got.c_str());
  assert(gpu::menu_rows_for(200, 3.0f) == 6 && gpu::menu_rows_for(10000, 1.0f) == 26);
}

bool g_check = true;
i32 g_choice = 1, g_number = 7;
constexpr std::array<std::string_view, 3> kChoices = {"one", "two", "three"};

void draw_menu(const char* what, i32 opacity, i32 scale_units) {
  using namespace gz::app;
  auto& ms = menu_system();
  TextPanel out{};
  set_menu_rows_fit(gpu::menu_rows_for(1080, 2.5f));
  ms.render(out, 0);
  out.menu_opacity = opacity;
  out.scale_units = scale_units;
  rec("== %s", what);
  gpu::emit_menu_panel_gpu(out, 1920, 1080);
}

void test_menu() {
  using namespace gz::app;
  auto& ms = menu_system();
  ms.reset();
  MenuBuilder root(ms, ms.root_page());
  root.submenu("test", [](MenuBuilder& m) {
    m.toggle("air walls", g_check)
        .choice("position", g_choice, kChoices)
        .int_range("count", g_number, 1, 20)
        .action("reload map", []() noexcept {})
        .heading("notes")
        .label("Practice ROM");
    for (int i = 0; i < 30; ++i)
      m.label("line");
  });
  root.action("about", []() noexcept {});
  root.back("close");
  ms.finalize_pages();
  ms.set_open(true);
  draw_menu("root", 60, 0);
  const u16 page = std::get<SubmenuData>(ms.page(ms.root_page())->items[0].data).target_page;
  ms.goto_page(page);
  draw_menu("test page", 60, 0);
  draw_menu("test page, opaque, large", 100, 48);
  draw_menu("test page, clear, small", 0, 32);
  ms.set_open(false);
  rec("== guide");
  gpu::emit_guide_band_gpu("A: select   B: back\nL: change", 1920, 1080, 2.5f, 1.0f);
  gpu::emit_guide_band_gpu("", 1920, 1080, 2.5f, 1.0f);  // nothing
  gpu::emit_guide_band_gpu("A", 1920, 1080, 2.5f, 0.0f);  // faded out: nothing
}

}  // namespace

int main() {
  test_rows_for();
  test_menu();
  // The menu's sizing fillers (0x7F) are never drawn, and no padlock (0x80) appears unasked for.
  assert(g_calls.find('\x7F') == std::string::npos && g_calls.find("U+007F") == std::string::npos);
  assert(g_calls.find('\x80') == std::string::npos && g_calls.find("U+0080") == std::string::npos);
  check_golden(g_calls);
  std::printf("test_gpu_menu: all checks passed (%zu draw lines)\n",
              static_cast<usize>(std::count(g_calls.begin(), g_calls.end(), '\n')));
  return 0;
}
