// Host test for the void out view: a ground map of one chunk (its octree built here from a set of
// cells, with Intersect, IntersectWater, deadly and depth fields) round Link, against FakeMemory laid
// out as the game's 1.1.1 build keeps the ground map manager, the record formats and Link's probe.
// Link walks, steps off, stands in a deadly column and leaves the map's box; each frame's lines and
// faces and the status text are hashed (the edge and wall caps and the draw budget included), and how
// many lines and faces each frame draws is checked.
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <map>
#include <utility>
#include <string_view>
#include <tuple>
#include <vector>

#include "core/string.hpp"
#include "fakes/fake_memory.hpp"
#include "features/views/voidmap.hpp"
#include "game/builds.hpp"
#include "game/env.hpp"
#include "game/offsets.hpp"
#include "render/overlay3d.hpp"

using namespace gz;

namespace {

constexpr uptr kMain = 0x10000000;
constexpr uptr kHeap = 0x40000000;
constexpr usize kHeapSize = 4u << 20;
const auto& build = game::kBuilds[1];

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
    h.u(static_cast<u32>(l.depth_test) | static_cast<u32>(l.xray) << 1);
  }
  h.u(static_cast<u32>(list.tris.size()));
  for (const auto& t : list.tris) {
    h.v3(t.a), h.v3(t.b), h.v3(t.c), h.u(t.rgba);
    h.u(static_cast<u32>(t.depth_test) | static_cast<u32>(t.xray) << 1);
  }
}

// A cell's record: its face masks, deadly and depth.
struct Cell {
  u8 intersect = 0, water = 0;
  bool deadly = false;
  u8 depth = 0;
};
using Key = std::tuple<int, int, int>;  // chunk cells, 0..255

constexpr u32 kRecordBits = 20;  // intersect 0..5, water 6..11, deadly 12, depth 13..16
constexpr int kChunkOrigin = -128;

// The chunk's octree: a node word per node per level (child mask | first child << 8), and the leaf
// records in the order the leaves are numbered.
struct Octree {
  std::array<std::vector<u32>, 8> words{};
  std::vector<Cell> leaves{};

  void node(int level, u32 index, std::array<int, 3> at, const std::map<Key, Cell>& cells) {
    const int size = 256 >> (level + 1);
    u32 mask = 0;
    std::array<std::array<int, 3>, 8> corners{};
    for (int c = 0; c < 8; ++c) {
      corners[c] = {at[0] + (c & 1) * size, at[1] + ((c >> 1) & 1) * size, at[2] + ((c >> 2) & 1) * size};
      const auto lo = cells.lower_bound({corners[c][0], -1, -1});
      for (auto it = lo; it != cells.end() && std::get<0>(it->first) < corners[c][0] + size; ++it) {
        const auto [x, y, z] = it->first;
        if (y >= corners[c][1] && y < corners[c][1] + size && z >= corners[c][2] && z < corners[c][2] + size) {
          mask |= 1u << c;
          break;
        }
      }
    }
    const u32 first = level < 7 ? static_cast<u32>(words[level + 1].size()) : static_cast<u32>(leaves.size());
    if (level < 7)
      words[level + 1].resize(words[level + 1].size() + static_cast<usize>(std::popcount(mask)));
    else
      leaves.resize(leaves.size() + static_cast<usize>(std::popcount(mask)));
    words[level][index] = mask | first << 8;
    u32 k = 0;
    for (int c = 0; c < 8; ++c) {
      if (!(mask >> c & 1u))
        continue;
      if (level < 7)
        node(level + 1, first + k, corners[c], cells);
      else
        leaves[first + k] = cells.at({corners[c][0], corners[c][1], corners[c][2]});
      ++k;
    }
  }
};

struct World {
  test::FakeMemory mem;
  uptr next = kHeap;
  uptr actor = 0, player = 0, probe = 0, cfg = 0, mgr = 0;

  World() {
    mem.add_region(kHeap, kHeapSize);
    const auto& lp = build.link_paths[0];
    mem.add_region(kMain + lp.global, 8);
    mem.add_region(kMain + build.phive_mgr_ptr, 8);
    mem.add_region(kMain + build.voxel_formats, 7 * 0x74);
    // Link: holder -> actor (Link's vtable), +0x270 -> components -> player, probe
    const uptr holder = alloc(lp.member + 0x10);
    w<uptr>(kMain + lp.global, holder);
    actor = alloc(0x400);
    w<uptr>(holder + lp.member, actor);
    w<uptr>(actor, kMain + build.vt_linkobj);
    const uptr comps = alloc(0x500);
    w<uptr>(actor + game::off::kActorComponents, comps);
    player = alloc(0x1400);
    probe = alloc(0x1200);
    w<uptr>(comps + game::off::kCompPlayer, player);
    w<uptr>(comps + game::off::kCompProbe, probe);
    const uptr owner = alloc(0x200);
    cfg = alloc(0x100);
    w<uptr>(probe + 0xA0, owner);
    w<uptr>(owner + 0x150, cfg);
    // the ground map manager: [[[[main + phive_mgr_ptr]] + 0xC0] + 0x170]; phive's raycast not ready
    const uptr hop = alloc(0x40), mowner = alloc(0x200), inner = alloc(0x200);
    mgr = alloc(0x100);
    w<uptr>(kMain + build.phive_mgr_ptr, hop);
    w<uptr>(hop, mowner);
    w<uptr>(mowner + 0xC0, inner);
    w<uptr>(inner + 0x170, mgr);
    // format 0 (and 1..6 the same): Intersect at bit 0, IntersectWater 6, deadly 12, depth 13
    for (u32 f = 0; f < 7; ++f) {
      const uptr base = kMain + build.voxel_formats + f * 0x74;
      constexpr std::array<std::pair<int, int>, 4> kFields = {{{0, 0}, {19, 6}, {20, 12}, {21, 13}}};
      for (const auto& [field, first] : kFields) {
        w<u8>(base + 4 + static_cast<u32>(field), 1);
        w<i32>(base + 0x1C + static_cast<u32>(field) * 4, first);
      }
    }
    game::set_active_env({&mem, kMain, &build});
  }
  ~World() { game::set_active_env({}); }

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

  // One area holding one chunk (and a null chunk pointer) built from `cells` (world cells).
  void ground(const std::map<Key, Cell>& world_cells) {
    std::map<Key, Cell> cells;
    for (const auto& [k, c] : world_cells) {
      const auto [x, y, z] = k;
      cells[{x - kChunkOrigin, y - kChunkOrigin, z - kChunkOrigin}] = c;
    }
    Octree t;
    t.words[0].resize(1);
    t.node(0, 0, {0, 0, 0}, cells);
    const uptr chunk = alloc(0x200);
    w<std::array<i32, 3>>(chunk, {kChunkOrigin, kChunkOrigin, kChunkOrigin});
    for (int level = 0; level < 8; ++level) {
      const uptr words = alloc(t.words[level].size() * 4 + 4);
      for (usize i = 0; i < t.words[level].size(); ++i)
        w<u32>(words + i * 4, t.words[level][i]);
      w<uptr>(chunk + 0x168 + static_cast<u32>(level) * 8, words);
      const uptr rec = chunk + 0x28 + static_cast<u32>(level) * 0x28;
      w<u32>(rec + 0x18, kRecordBits);
      w<u32>(rec + 0x1C, level == 3 ? 9u : 0u);  // a format past the 7: read as format 0
      if (level != 7) {
        w<uptr>(rec + 0x10, alloc(16));
        continue;
      }
      const usize n = t.leaves.size();
      const uptr data = alloc(n * kRecordBits / 8 + 8);
      std::vector<u8> bits(n * kRecordBits / 8 + 8, 0);
      for (usize i = 0; i < n; ++i) {
        const Cell& c = t.leaves[i];
        const u32 v = static_cast<u32>(c.intersect) | static_cast<u32>(c.water) << 6 |
                      static_cast<u32>(c.deadly) << 12 | static_cast<u32>(c.depth) << 13;
        for (u32 b = 0; b < kRecordBits; ++b)
          if (v >> b & 1u) {
            const usize at = i * kRecordBits + b;
            bits[at >> 3] |= static_cast<u8>(1u << (at & 7));
          }
      }
      assert(mem.write_bytes(data, bits).has_value());
      w<uptr>(rec + 0x10, data);
    }
    const uptr area = alloc(0x100), holder = alloc(0x40), list = alloc(16);
    constexpr i32 kNodeOffset = 0x40;
    w<i32>(mgr + 0x24, kNodeOffset);
    w<uptr>(mgr + 0x18, area + kNodeOffset);
    w<uptr>(area + kNodeOffset + 0x08, mgr + 0x10);  // the list's end
    w<uptr>(area + 0x90, holder);
    w<i32>(holder + 0x28, 2);
    w<uptr>(holder + 0x30, list);
    w<uptr>(list, chunk);
    w<uptr>(list + 8, 0);
  }

  struct Probe {
    Vec3 pos{}, probe_pos{};
    u32 flags = 0, pflags = 0;
    f32 height = 1.0f, ray_len = 30.0f, level = 0.0f;
    bool cfg_ready = true, on_map = false, has_point = false;
    Vec3 landed{}, point{}, aabb_min{}, aabb_max{};
  };
  void link(const Probe& p) {
    w<Vec3>(actor + 0x31C, p.pos);
    w<u32>(player + 0x13D0, p.flags);
    w<u32>(probe + 0xA8, p.pflags);
    w<f32>(probe + 0x1164, p.height);
    w<Vec3>(probe + 0xE0, p.probe_pos);
    w<Vec3>(probe + 0xEC, p.aabb_max);
    w<Vec3>(probe + 0xF8, p.aabb_min);
    w<u8>(cfg + 0x65, p.cfg_ready ? 1 : 0);
    w<f32>(cfg + 0x44, p.ray_len);
    w<u8>(probe + 0x37C, p.on_map ? 1 : 0);
    w<Vec3>(probe + 0x360, p.landed);
    w<u8>(probe + game::off::kProbeCHit, p.has_point ? 1 : 0);
    w<Vec3>(probe + game::off::kProbeCPoint, p.point);
    w<f32>(probe + 0x115C, p.level);
  }
};

// The ground: a floor (cells over it mapped, its -Y face solid) with a raised step and a gap, a
// strip of water faces, a checkerboard of deadly cells off one side and deep deadly cells far below.
std::map<Key, Cell> make_ground() {
  std::map<Key, Cell> cells;
  constexpr int kFloorY = 10;
  for (int x = -22; x <= 22; ++x) {
    for (int z = -22; z <= 22; ++z) {
      if (x >= 6 && x <= 8 && z >= -3 && z <= 3)
        continue;  // a gap
      const int y = x >= -12 && x <= -8 && z >= -6 && z <= 6 ? kFloorY + 2 : kFloorY;  // a step
      Cell c{.intersect = 0x04};
      if (x == -22 || x == 22)
        c.intersect |= x < 0 ? 0x01 : 0x02;
      if (z >= 12 && z <= 13)
        c.water = 0x04;
      cells[{x, y, z}] = c;
      cells[{x, y + 1, z}] = Cell{};  // the space over it, open
    }
  }
  for (int x = 24; x <= 60; ++x)
    for (int z = -30; z <= 30; ++z)
      if ((x + z) % 2 == 0)
        cells[{x, kFloorY, z}] = Cell{.intersect = 0x04, .deadly = true, .depth = static_cast<u8>(x % 3 ? 9 : 2)};
  for (int x = -40; x <= -26; ++x)
    for (int z = -10; z <= 10; ++z)
      cells[{x, -70, z}] = Cell{.intersect = 0x04, .deadly = true, .depth = 15};
  cells[{-30, -71, 0}] = Cell{.intersect = 0x04};  // safe ground under one of them
  return cells;
}

// What a frame drew.
struct Drawn {
  usize lines = 0, faces = 0;
};

Drawn frame(Hash& h, features::VoidMapFeature& vm) {
  static render::Overlay3DList list{};
  list.clear();
  render::Overlay3D ov(list);
  Mat44 cam{};
  cam.m[0][0] = 1e-4f;
  cam.m[1][1] = 1e-4f;
  ov.set_camera(cam);
  vm.on_frame(false);
  vm.on_overlay(ov);
  hash_list(h, list);
  FixedString<64> text;
  auto out = text.sink();
  vm.status_text(out);
  h.s(text.view());
  return {list.lines.size(), list.tris.size()};
}

}  // namespace

int main() {
  static World wd;
  auto& vm = features::voidmap_feature();
  Hash h;
  vm.shown = true;
  // no ground map yet: the manager's list is empty
  wd.w<i32>(wd.mgr + 0x24, 0x40);
  wd.w<uptr>(wd.mgr + 0x18, wd.mgr + 0x10);
  World::Probe p{.pos = {0.4f, 11.0f, 0.6f}, .probe_pos = {0.4f, 11.6f, 0.6f}, .on_map = true, .has_point = true,
                 .landed = {0.4f, 10.0f, 0.6f}, .point = {0.5f, 11.5f, 0.5f},
                 .aabb_min = {-40.0f, -80.0f, -40.0f}, .aabb_max = {70.0f, 40.0f, 40.0f}};
  wd.link(p);
  Drawn d = frame(h, vm);
  assert(d.lines == 59 && d.faces == 32);  // no ground yet: what the probe alone draws
  wd.ground(make_ground());
  for (int k = 0; k < 30; ++k) {  // an empty map is read again 30 frames on: 43 faces more from then on
    d = frame(h, vm);
    assert(d.lines == 59 && d.faces == (k < 28 ? 32u : 75u));
  }
  struct Step {
    Vec3 at;
    bool on_map;
    u32 flags, pflags;
    std::array<bool, 7> show;  // ground, deadly, ring, shift, bounds, areas, xray
    usize lines, faces;        // drawn
  };
  constexpr u32 kFar = 0x2000000u, kDeadly = 0x80000u, kOutside = 0x40000u;
  const std::array<Step, 16> steps = {{
      {{0.4f, 11.0f, 0.6f}, true, 0, 0, {true, true, true, true, true, true, false}, 51, 75},
      {{1.6f, 11.0f, 0.6f}, true, 0, 0, {true, true, true, true, true, true, false}, 77, 75},
      {{3.2f, 11.0f, -1.4f}, true, 0, 0, {true, false, true, true, false, true, true}, 156, 69},
      {{7.5f, 11.0f, 0.5f}, false, 0, 0, {true, true, true, true, true, true, false}, 422, 262},  // over the gap
      {{7.5f, 8.0f, 0.5f}, false, kFar, 0, {true, true, true, true, true, true, false}, 439, 262},  // falling in it
      {{-10.0f, 13.0f, 2.0f}, true, 0, 0, {true, true, false, true, true, true, false}, 19, 53},  // on the step
      {{-14.0f, 11.0f, 9.0f}, true, 0, 0, {false, true, true, true, true, true, false}, 8, 41},
      {{18.0f, 11.0f, 0.0f}, true, 0, 0, {true, true, true, true, true, true, false}, 449, 875},  // by the deadly cells
      {{26.3f, 11.0f, 0.2f}, true, kDeadly, 0, {true, true, true, true, true, true, true}, 435, 960},
      {{40.0f, 11.0f, 5.0f}, true, kDeadly, 0, {true, true, true, false, true, true, false}, 640, 960},
      {{-24.0f, 11.0f, 0.0f}, false, 0, 0, {true, true, true, true, true, true, false}, 87, 60},  // off the floor
      // over the deep ones
      {{-33.0f, -30.0f, 0.0f}, false, kFar, 0, {true, true, true, true, true, true, false}, 82, 60},
      {{-33.0f, -60.0f, 0.0f}, false, kDeadly, 0, {true, true, true, true, true, true, false}, 61, 61},
      {{68.0f, 11.0f, 30.0f}, false, kDeadly, kOutside, {true, true, true, true, true, true, false}, 741, 422},
      {{0.4f, 11.0f, 0.6f}, true, 0, 0, {true, true, true, true, true, true, false}, 77, 75},
      {{0.4f, 11.0f, 0.6f}, true, 0, 0, {true, true, true, true, true, true, false}, 51, 75},
  }};
  for (usize k = 0; k < steps.size(); ++k) {
    const Step& s = steps[k];
    p.pos = s.at;
    p.probe_pos = s.at + Vec3{0.0f, k % 5 == 3 ? 9.0f : 0.6f, 0.0f};  // a far one: the default height
    p.on_map = s.on_map;
    p.flags = s.flags;
    p.pflags = s.pflags;
    p.has_point = k != 6;
    p.point = s.at + Vec3{k % 2 ? 3.0f : -1.5f, 0.5f, k % 3 ? 2.0f : -4.0f};
    p.level = 0.5f * static_cast<f32>(k);
    p.ray_len = k % 4 == 0 ? 6000.0f : 12.0f;  // over 5000: the default
    p.cfg_ready = k != 9;
    p.landed = {s.at.x, 10.0f, s.at.z};
    wd.link(p);
    vm.show_ground = s.show[0];
    vm.show_deadly = s.show[1];
    vm.show_ring = s.show[2];
    vm.show_shift = s.show[3];
    vm.show_bounds = s.show[4];
    vm.show_areas = s.show[5];
    vm.xray = s.show[6];
    d = frame(h, vm);
    if (d.lines != s.lines || d.faces != s.faces)
      std::printf("step %zu: %zu lines %zu faces, not %zu %zu\n", k, d.lines, d.faces, s.lines, s.faces);
    assert(d.lines == s.lines && d.faces == s.faces);
  }
  // the frames go by: rebuilt after kRebuildFrames (on the 93rd), the ground round him drawn from then on
  Drawn walked{};
  for (int k = 0; k < 130; ++k) {
    p.pos = {0.4f + 0.05f * static_cast<f32>(k), 11.0f, 0.6f};
    p.probe_pos = p.pos + Vec3{0.0f, 0.6f, 0.0f};
    p.on_map = true;
    p.flags = 0;
    p.pflags = 0;
    wd.link(p);
    d = frame(h, vm);
    assert(k < 92 ? d.lines == 51 : d.lines > 400);
    walked.lines += d.lines;
    walked.faces += d.faces;
  }
  assert(walked.lines == 21417 && walked.faces == 12795);
  std::printf("voidmap hash %#llx\n", static_cast<unsigned long long>(h.h));
  std::fflush(stdout);
  assert(h.h == 0x7d4bd1807a8627cfull);
  vm.shown = false;
  std::puts("test_voidmap: ok");
  return 0;
}
