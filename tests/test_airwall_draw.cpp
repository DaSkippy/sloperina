// Host test for the air walls: every map of the generated table drawn round Link standing in each of
// its first walls, with the kinds ticked in turn and the void areas shown or not, against FakeMemory
// laid out as the game's 1.1.1 build keeps the current map's name, Link and the camera. Hashes the
// lines and faces drawn (the overlay's cap of lines included), the link text and the wall geometry;
// checks that each map's walls are built, all of them, and how many lines and faces are drawn.
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string_view>

#include "core/string.hpp"
#include "fakes/fake_log.hpp"
#include "fakes/fake_memory.hpp"
#include "features/views/airwall.hpp"
#include "features/views/airwall_geom.hpp"
#include "features/views/voidmap.hpp"
#include "game/builds.hpp"
#include "game/env.hpp"
#include "game/gamedata.hpp"
#include "game/patch_abi.hpp"
#include "render/overlay3d.hpp"

#include "game/generated/data.h"

using namespace gz;

namespace {

constexpr uptr kMain = 0x10000000;
constexpr uptr kHeap = 0x40000000;
constexpr usize kHeapSize = 1u << 20;
const auto& build = game::kBuilds[1];

// FNV-1a over what is drawn and said.
struct Hash {
  u64 h = 0xcbf29ce484222325ull;
  void bytes(const void* p, usize n) {
    const auto* b = static_cast<const u8*>(p);
    for (usize i = 0; i < n; ++i)
      h = (h ^ b[i]) * 0x100000001b3ull;
  }
  void f(f32 v) { bytes(&v, 4); }
  void u(u32 v) { bytes(&v, 4); }
  void v3(Vec3 v) { f(v.x), f(v.y), f(v.z); }
  void s(std::string_view t) { bytes(t.data(), t.size()), u(0xFFu); }
};

void hash_list(Hash& h, const render::Overlay3DList& list) {
  h.u(static_cast<u32>(list.lines.size()));
  for (const auto& l : list.lines) {
    h.v3(l.a), h.v3(l.b), h.u(l.rgba), h.f(l.width);
    h.u(static_cast<u32>(l.depth_test) | static_cast<u32>(l.xray) << 1 | static_cast<u32>(l.hit) << 2 |
        static_cast<u32>(l.rank) << 8);
  }
  h.u(static_cast<u32>(list.tris.size()));
  for (const auto& t : list.tris) {
    h.v3(t.a), h.v3(t.b), h.v3(t.c), h.u(t.rgba);
    h.u(static_cast<u32>(t.depth_test) | static_cast<u32>(t.xray) << 1 | static_cast<u32>(t.hit) << 2 |
        static_cast<u32>(t.rank) << 8);
  }
  h.u(list.link_box.has_value() ? 1u : 0u);
}

Mat44 test_camera() {
  Mat44 m{};
  m.m[0][0] = 1e-4f;
  m.m[1][1] = 1e-4f;
  return m;
}

// Guest memory: GameDataMgr with the current map's String64, the drawn position, the camera.
struct World {
  test::FakeMemory mem;
  uptr next = kHeap;
  uptr disp = 0, cam = 0, map_text = 0;

  World() {
    mem.add_region(kHeap, kHeapSize);
    for (const u32 off : {build.gd_mgr_ptr, build.camera_ptr, build.disp_ptr})
      mem.add_region(kMain + off, 0x20);
    // [[main + gd_mgr_ptr]] -> the manager; its String64 type with the current map at index 1
    const uptr mgr = alloc(0x1000), table = alloc(16 * 8), objects = alloc(4 * game::kStrStride);
    w<uptr>(kMain + build.gd_mgr_ptr, kMain + build.gd_mgr_ptr + 0x10);
    w<uptr>(kMain + build.gd_mgr_ptr + 0x10, mgr);
    w<game::GdTypeEntry>(mgr + game::kGdStringType, game::GdTypeEntry{.vtable = 0,
                                                                     .count = 4,
                                                                     .pad_0c = 0,
                                                                     .objects = objects,
                                                                     .table = table,
                                                                     .pad_20 = 0,
                                                                     .table_size = 16});
    const u32 slot = game::field::kCurrentMap.hash % 16;
    w<u32>(table + slot * 8u, game::field::kCurrentMap.hash);
    w<u32>(table + slot * 8u + 4u, 1u);
    map_text = alloc(0x80);
    w<uptr>(objects + game::kStrStride + game::kStrValue, map_text);
    w<u32>(objects + game::kStrStride + game::kStrValue + 8u, 64u);
    disp = alloc(0x300);
    chain(kMain + build.disp_ptr, {0, 0}, disp);
    cam = alloc(0x200);
    chain(kMain + build.camera_ptr, {0, 0x68}, cam);
    w<Vec3>(cam + 0x50, Vec3{0.0f, 1.0f, 0.0f});
  }
  uptr alloc(usize size) {
    const uptr p = next;
    next += (size + 15) & ~static_cast<usize>(15);
    assert(next <= kHeap + kHeapSize);
    return p;
  }
  template <typename T>
  void w(uptr addr, const T& v) {
    assert(mem.write<T>(addr, v).has_value());
  }
  void chain(uptr start, std::initializer_list<u32> offs, uptr target) {
    uptr p = start;
    usize i = 0;
    for (const u32 off : offs) {
      const uptr to = ++i == offs.size() ? target : alloc(0x40);
      w<uptr>(p + off, to);
      p = to;
    }
  }
  void map(std::string_view name) {
    std::array<u8, 64> text{};
    std::memcpy(text.data(), name.data(), name.size() < 63 ? name.size() : 63);
    assert(mem.write_bytes(map_text, text).has_value());
  }
  void link_at(Vec3 p) { w<Vec3>(disp + 0x29C, p); }
  void camera(Vec3 eye, Vec3 at) {
    w<std::array<f64, 3>>(cam + 0x60, {eye.x, eye.y, eye.z});
    w<std::array<f64, 3>>(cam + 0x78, {at.x, at.y, at.z});
  }
};

// The geometry built for a map, as the feature logs it ("air walls: <map>: <built> of <listed> walls, ..."):
// how many times, and the last one's counts.
struct Built {
  usize times = 0;
  int walls = -1, listed = -1;
};
constinit Built g_built{};

void on_printed(std::string_view line) noexcept {
  const usize walls = line.find(" walls, ");
  if (!line.starts_with("air walls: ") || walls == std::string_view::npos)
    return;
  const usize from = line.rfind(": ", walls) + 2;
  const FixedString<32> counts(sv_slice(line, from, walls - from));
  if (std::sscanf(counts.c_str(), "%d of %d", &g_built.walls, &g_built.listed) == 2)
    ++g_built.times;
}

// What a frame drew.
struct Drawn {
  usize lines = 0, faces = 0;
};

// `taken`: lines other features drew first; the walls get the room left (and are what's counted).
Drawn frame(Hash& h, features::AirwallFeature& aw, usize taken = 0) {
  aw.on_frame(false);
  static render::Overlay3DList list{};
  list.clear();
  render::Overlay3D ov(list);
  ov.set_camera(test_camera());
  for (usize i = 0; i < taken; ++i)
    ov.line({0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, 0xFFFFFFFFu);
  aw.on_overlay(ov);
  hash_list(h, list);
  FixedString<64> text;
  auto out = text.sink();
  aw.link_text(out);
  h.s(text.view());
  return {list.lines.size() - taken, list.tris.size()};
}

}  // namespace

int main() {
  static World wd;
  game::set_active_env({&wd.mem, kMain, &build});
  auto& aw = features::airwall_feature();
  auto& vm = features::voidmap_feature();
  test::fake_log().printed = on_printed;
  Hash h;
  // no map name: nothing
  aw.shown = true;
  Drawn d = frame(h, aw);
  assert(d.lines == 0 && d.faces == 0 && g_built.times == 0);
  const auto maps = game::data::airmaps();
  usize walls_seen = 0;
  Drawn all{};                           // lines and faces drawn by the walls over every stand
  usize with_lines = 0, with_faces = 0;  // stands that drew any
  for (usize m = 0; m < maps.size(); ++m) {
    wd.map(maps[m].map);
    const auto walls = game::data::airwalls_for(maps[m]);
    // Link in each of the first walls (his physics position at its centre), then away from all
    const usize stands = walls.size() < 6 ? walls.size() : 6;
    for (usize k = 0; k <= stands; ++k) {
      const airwall_t& wall = walls[k < stands ? k : 0];
      const Vec3 at = k < stands ? Vec3{wall.t[0], wall.t[1] - 0.585f, wall.t[2]}
                                 : Vec3{wall.t[0] + 500.0f, wall.t[1], wall.t[2] - 500.0f};
      wd.link_at(at);
      wd.camera(at + Vec3{3.0f, 4.0f, -8.0f}, at);
      const int pass = static_cast<int>((m + k) % 4);
      aw.shown = pass != 3;
      aw.show_push = pass != 1;
      aw.show_block = pass != 2;
      aw.show_all = pass == 0 || pass == 3;
      aw.xray = pass == 2;
      vm.shown = pass != 1;
      vm.show_areas = pass != 2;
      vm.xray = pass == 0;
      d = frame(h, aw, k % 3 == 1 ? 1700 : k % 3 == 2 ? 2040 : 0);
      all.lines += d.lines;
      all.faces += d.faces;
      with_lines += d.lines != 0;
      with_faces += d.faces != 0;
    }
    // built once on the map, every wall of the table
    assert(g_built.times == m + 1 && g_built.walls == static_cast<int>(walls.size()) &&
           g_built.listed == static_cast<int>(walls.size()));
    walls_seen += walls.size();
    // the geometry the levitation check uses, at the first wall's centre and round it
    for (const airwall_t& wall : walls.first(walls.size() < 4 ? walls.size() : 4)) {
      const features::WallFrame f = features::WallFrame::of(wall);
      for (const f32 d : {0.0f, 0.3f, 1.7f}) {
        const Vec3 p{wall.t[0] + d, wall.t[1] - d, wall.t[2] + 0.5f * d};
        h.f(features::wall_penetration(wall, data_airshapes, p, 0.1f));
        h.v3(f.to_local(p));
        h.v3(f.to_world(p));
      }
    }
  }
  std::printf("airwall stands: %zu lines, %zu faces; %zu with lines, %zu with faces\n", all.lines, all.faces,
              with_lines, with_faces);
  assert(maps.size() == 71 && walls_seen == 3635);
  assert(all.lines == 11110 && all.faces == 1638 && with_lines == 170 && with_faces == 82);
  // the first map again: built again; nothing of it drawn where Link was left
  wd.map(maps[0].map);
  d = frame(h, aw);
  assert(d.lines == 0 && d.faces == 0);
  assert(g_built.times == maps.size() + 1 &&
         g_built.walls == static_cast<int>(game::data::airwalls_for(maps[0]).size()));
  test::fake_log().printed = nullptr;
  std::printf("airwall maps %zu walls %zu hash %#llx\n", maps.size(), walls_seen,
              static_cast<unsigned long long>(h.h));
  std::fflush(stdout);
  assert(h.h == 0x891b9a9f6eb0d4aeull);
  aw.shown = false;
  vm.shown = false;
  game::set_active_env({});
  std::puts("test_airwall_draw: ok");
  return 0;
}
