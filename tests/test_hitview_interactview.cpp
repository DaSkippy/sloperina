// Host tests for the hitboxes and interaction ranges views: a frame of each against FakeMemory laid out
// as the game's 1.1.1 build keeps the actors, phive's worlds, the camera and Link, and what they draw,
// reply and say.
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string_view>
#include <vector>

#include "core/string.hpp"
#include "fakes/fake_memory.hpp"
#include "features/views/hitview.hpp"
#include "features/views/interactview.hpp"
#include "game/builds.hpp"
#include "game/env.hpp"
#include "game/offsets.hpp"
#include "render/overlay3d.hpp"

#include "game/generated/data.h"

using namespace gz;

namespace {

constexpr uptr kMain = 0x10000000;
constexpr uptr kHeap = 0x40000000;
constexpr usize kHeapSize = 8u << 20;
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
}

// A camera whose picture holds x and y within +-10000, z from 0 on.
Mat44 test_camera() {
  Mat44 m{};
  m.m[0][0] = 1e-4f;
  m.m[1][1] = 1e-4f;
  return m;
}

// Guest memory: the globals of main the views read, and a heap handed out in order.
struct World {
  test::FakeMemory mem;
  uptr next = kHeap;
  uptr mgr = 0;
  uptr last_entry = 0;

  World() {
    mem.add_region(kHeap, kHeapSize);
    for (const u32 off : {build.actor_mgr_ptr, build.phive_mgr_ptr, build.camera_ptr, build.disp_ptr,
                          build.frame_counter})
      mem.add_region(kMain + off, 8);
    mgr = alloc(0x100);
    w<uptr>(kMain + build.actor_mgr_ptr, mgr);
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
  uptr str(std::string_view s) {
    const uptr p = alloc(s.size() + 16);
    assert(mem.write_bytes(p, {reinterpret_cast<const u8*>(s.data()), s.size()}).has_value());
    return p;
  }
  // follow(start, offs) reaches target.
  void chain(uptr start, std::initializer_list<u32> offs, uptr target) {
    uptr p = start;
    usize i = 0;
    for (const u32 off : offs) {
      const uptr to = ++i == offs.size() ? target : alloc(0x200);
      w<uptr>(p + off, to);
      p = to;
    }
  }
  // A running actor in the actor tree (each one the last's same-key entry).
  uptr actor(std::string_view name, Vec3 pos, f32 yaw = 0.0f) {
    const uptr a = alloc(0x1000);
    w<uptr>(a + 0x20, str(name));
    w<u32>(a + 0x2C, 4);
    w<Vec3>(a + game::off::kActorPos, pos);
    const f32 c = std::cos(yaw), s = std::sin(yaw);
    w<std::array<f32, 9>>(a + game::off::kActorRot, {c, 0.0f, s, 0.0f, 1.0f, 0.0f, -s, 0.0f, c});
    const uptr e = alloc(0x40);
    w<uptr>(e + 0x28, a);
    if (last_entry)
      w<uptr>(last_entry + 0x38, e);
    else
      w<uptr>(mgr + 0x38, e + 8);
    last_entry = e;
    return a;
  }
  void camera(Vec3 eye, Vec3 at) {
    const uptr cam = alloc(0x200);
    chain(kMain + build.camera_ptr, {0, 0x68}, cam);
    w<std::array<f64, 3>>(cam + 0x60, {eye.x, eye.y, eye.z});
    w<std::array<f64, 3>>(cam + 0x78, {at.x, at.y, at.z});
    w<Vec3>(cam + 0x50, Vec3{0.0f, 1.0f, 0.0f});
  }
  void link_at(Vec3 p) {
    const uptr disp = alloc(0x300);
    chain(kMain + build.disp_ptr, {0, 0}, disp);
    w<Vec3>(disp + 0x29C, p);
  }
};

// --- hitboxes ---------------------------------------------------------------------------------

struct Phive {
  World& wd;
  std::array<uptr, 2> worlds{};
  std::array<uptr, 2> arrays{};
  std::array<std::vector<uptr>, 2> blocks{};
  std::array<u32, 2> count{};

  explicit Phive(World& w) : wd(w) {
    const uptr c = wd.alloc(0x200);
    wd.chain(kMain + build.phive_mgr_ptr, {0, 0, 0xC0}, c);
    for (u32 i = 0; i < 2; ++i) {
      worlds[i] = wd.alloc(0x200);
      wd.chain(c, {0xC8u + 8 * i, 0xE0}, worlds[i]);
      arrays[i] = wd.alloc(8 * 32);
      wd.w<uptr>(worlds[i] + 0x48, arrays[i]);
    }
  }
  // The next body slot of world w.
  uptr body(u32 w) {
    if (count[w] % 42 == 0) {
      const uptr b = wd.alloc(42 * 0xC0);
      wd.w<uptr>(arrays[w] + 8 * blocks[w].size(), b);
      blocks[w].push_back(b);
    }
    const uptr b = blocks[w].back() + (count[w] % 42) * 0xC0;
    ++count[w];
    wd.w<u32>(worlds[w] + 0x130, count[w]);
    return b;
  }
  // A convex shape: points (one a sphere, two a capsule), its radius, faces (first index, count)
  // over `index`.
  uptr shape(std::initializer_list<Vec3> pts, f32 r, std::initializer_list<std::array<u8, 2>> faces = {},
             std::initializer_list<u8> index = {}) {
    const uptr s = wd.alloc(0x400);
    wd.w<u32>(s + 0x08, 0x400);
    wd.w<u32>(s + 0x38, 0x80 - 0x38), wd.w<u32>(s + 0x3C, static_cast<u32>(pts.size()));
    usize k = 0;
    for (const Vec3& p : pts)
      wd.w<Vec3>(s + 0x80 + 12 * k++, p);
    wd.w<f32>(s + 0x68, r);
    if (faces.size()) {
      wd.w<u32>(s + 0x48, 0x300 - 0x48), wd.w<u32>(s + 0x4C, static_cast<u32>(faces.size()));
      k = 0;
      for (const auto& f : faces) {
        wd.w<u16>(s + 0x300 + 4 * k, f[0]);
        wd.w<u8>(s + 0x302 + 4 * k++, f[1]);
      }
      wd.w<u32>(s + 0x50, 0x380 - 0x50), wd.w<u32>(s + 0x54, static_cast<u32>(index.size()));
      k = 0;
      for (const u8 i : index)
        wd.w<u8>(s + 0x380 + k++, i);
    }
    return s;
  }
  // A switched-on body of `actor` (0: scenery) at pos, turned yaw round y.
  void add(u32 w, uptr actor, int layer, u64 mask, uptr shape, Vec3 pos, f32 yaw = 0.0f, bool contacts = true) {
    const uptr b = body(w);
    const f32 c = std::cos(yaw), s = std::sin(yaw);
    wd.w<std::array<f32, 16>>(b, {c, 0.0f, -s, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, s, 0.0f, c, 0.0f,
                                  pos.x, pos.y, pos.z, 1.0f});
    wd.w<Vec3>(b + 0x60, pos + Vec3{1.0f, 1.0f, 1.0f});
    wd.w<uptr>(b + 0x78, shape);
    const uptr owner = wd.alloc(0x200);
    wd.w<uptr>(b + 0xB8, owner);
    if (actor) {
      const uptr al = wd.alloc(0x20);
      wd.w<uptr>(al + 8, actor);
      wd.w<uptr>(owner + 0x108, al);
    }
    wd.w<u64>(owner + 0x120, mask);
    const uptr lo = wd.alloc(0x20);
    wd.w<u64>(lo + 8, static_cast<u64>(layer));
    wd.w<u32>(lo + 0xC, static_cast<u32>(actor & 0xFFFFFF));
    wd.w<uptr>(owner + 0x150, lo);
    if (contacts)
      wd.w<uptr>(owner + 0x158, wd.alloc(0x10));
  }
};

// crowd: more bodies than are kept, and than the budget draws.
void test_hitview(bool crowd) {
  World wd;
  Phive ph(wd);
  const Vec3 link{0.0f, 0.0f, 20.0f};
  wd.link_at(link);
  wd.camera({0.0f, 3.0f, 12.0f}, {0.0f, 1.0f, 20.0f});
  const uptr enemy = wd.actor("Enemy_Octarock", {2.0f, 0.0f, 24.0f});
  const uptr rupee = wd.actor("Obj_Rupee_Green", {-2.0f, 0.0f, 22.0f});
  const uptr bomb = wd.actor("Item_Bomb", {1.0f, 0.0f, 18.0f});
  const uptr nut = wd.actor("Obj_DekuNut", {3.0f, 0.5f, 19.0f});
  const uptr chu = wd.actor("Obj_Bombchu", {-3.0f, 0.5f, 19.0f});
  const uptr pot = wd.actor("Obj_Pot_A_01", {-1.0f, 0.0f, 26.0f});
  const uptr gone = wd.actor("Enemy_Gone", {0.5f, 0.0f, 23.0f});
  wd.w<u32>(gone + 0x2C, 7);
  game::set_active_env({&wd.mem, kMain, &build});

  const uptr ball = ph.shape({{0.0f, 1.0f, 0.0f}}, 0.5f);
  const uptr pill = ph.shape({{0.0f, 0.2f, 0.0f}, {0.0f, 1.4f, 0.3f}}, 0.35f);
  const uptr blast = ph.shape({{0.0f, 0.0f, 0.0f}}, 2.5f);
  const uptr fizz = ph.shape({{0.0f, 0.0f, 0.0f}}, 1.5f);
  // A cube with its six faces, and one whose faces point past its points (drawn as its box).
  const std::initializer_list<Vec3> cube = {{-0.5f, 0, -0.5f}, {0.5f, 0, -0.5f}, {0.5f, 1, -0.5f}, {-0.5f, 1, -0.5f},
                                            {-0.5f, 0, 0.5f},  {0.5f, 0, 0.5f},  {0.5f, 1, 0.5f},  {-0.5f, 1, 0.5f}};
  const uptr box = ph.shape(cube, 0.05f, {{0, 4}, {4, 4}, {8, 4}, {12, 4}, {16, 4}, {20, 4}},
                            {0, 1, 2, 3, 4, 7, 6, 5, 0, 4, 5, 1, 1, 5, 6, 2, 2, 6, 7, 3, 3, 7, 4, 0});
  const uptr bad = ph.shape({{-0.3f, 0.1f, -0.7f}, {0.9f, 0.4f, 0.2f}, {0.1f, 1.3f, -0.2f}, {-0.6f, 0.8f, 0.6f}},
                            0.0f, {{0, 3}, {2, 9}}, {0, 1, 2, 3});
  const uptr wedge = ph.shape({{0, 0, 0}, {1, 0, 0}, {0, 0, 1}, {0, 1, 0}}, 0.0f,
                              {{0, 3}, {3, 3}, {6, 3}, {9, 3}}, {0, 2, 1, 0, 1, 3, 1, 2, 3, 2, 0, 3});

  ph.add(1, enemy, 8, 1u << 2, ball, {2.0f, 0.5f, 24.0f});           // attack
  ph.add(1, enemy, 2, 0, pill, {2.0f, 0.0f, 24.0f}, 0.4f);           // hurt
  ph.add(1, rupee, 0, 0, ball, {-2.0f, 0.0f, 22.0f});                // pickup
  ph.add(1, nut, 1, 0, ball, {3.0f, 0.5f, 19.0f});                   // pickup (prefix)
  ph.add(1, chu, 0, 0, ball, {-3.0f, 0.5f, 19.0f});                  // pickup (by name)
  ph.add(1, bomb, 12, 0, blast, {1.0f, 0.0f, 18.0f});                // a bomb's blast: attack
  ph.add(1, pot, 12, 0, blast, {-1.0f, 0.0f, 26.0f});                // not explosive
  ph.add(1, bomb, 12, 0, fizz, {1.0f, 0.0f, 18.5f});                 // too small
  ph.add(1, gone, 8, 1u << 2, ball, {0.5f, 0.0f, 23.0f});            // not running
  ph.add(1, enemy, 8, 1u << 2, ball, {2.0f, 0.5f, 24.0f}, 0, false);  // no contacts
  ph.add(0, enemy, 4, 1u << 3, box, {2.5f, 0.0f, 25.0f}, 0.3f);      // bump
  ph.add(0, pot, 1, 1u << 3, bad, {-1.0f, 0.0f, 26.0f}, 1.1f);       // bump, as its box
  ph.add(0, pot, 0, 1u << 3, wedge, {-1.5f, 0.2f, 25.0f}, -0.7f);    // bump
  ph.add(0, 0, 0, 1u << 3, wedge, {0.0f, 0.0f, 21.0f});              // scenery: none
  ph.add(0, pot, 0, 0, wedge, {0.0f, 0.0f, 21.0f});                  // doesn't hit Link
  ph.add(0, pot, 0, 1u << 3, ball, {40.0f, 0.0f, 80.0f});            // too far
  // More than the 384 kept: the nearest of the earliest kinds are.
  for (int i = 0; crowd && i < 420; ++i) {
    const f32 a = static_cast<f32>(i) * 0.37f, d = 1.0f + static_cast<f32>(i % 23) * 0.9f;
    ph.add(i % 3 ? 0 : 1, i % 3 ? pot : enemy, i % 3 ? 4 : 2, i % 3 ? 1u << 3 : 0, i % 2 ? box : pill,
           {link.x + std::sin(a) * d, 0.0f, link.z + std::cos(a) * d}, a);
  }

  auto& hv = features::hitview_feature();
  hv.shown = true;
  Hash h;
  for (int pass = 0; pass < 3; ++pass) {
    // fill, then outline, then each kind its own
    for (usize p = 0; p < features::kHitParts; ++p)
      hv.style[p] = pass == 0 ? features::kHitFill : pass == 1 ? features::kHitOutline : static_cast<i32>(p % 3);
    hv.on_frame(false);
    static render::Overlay3DList list{};
    list.clear();
    render::Overlay3D ov(list);
    ov.set_camera(test_camera());
    hv.on_overlay(ov);
    hash_list(h, list);
    FixedString<128> status;
    auto ss = status.sink();
    hv.status_text(ss);
    h.s(status.view());
  }

  static std::array<char, 1 << 17> reply{};
  StringSink out(reply);
  assert(hv.remote_hitlist("", out));
  h.s(out.view());
  out.clear();
  assert(hv.remote_hitlist("Octa", out));
  h.s(out.view());
  out.clear();
  for (const std::string_view name : {"Enemy_Octarock", "Obj_Rupee_Green", "Item_Bomb", "Obj_Pot_A_01", "Obj_Bombchu",
                                      "Obj_DekuNut", "Nobody"}) {
    assert(hv.remote_hitparts(name, out) == (name != "Nobody"));
  }
  h.s(out.view());
  std::printf("hitview hash %#llx\n", static_cast<unsigned long long>(h.h));
  assert(h.h == (crowd ? 0x6eb5b673e835da6eull : 0x6d68e36b70f1f568ull));
  hv.shown = false;
  game::set_active_env({});
}

// --- interaction ranges -------------------------------------------------------------------------

void test_interactview() {
  World wd;
  const Vec3 link{0.0f, 0.0f, 30.0f};
  wd.link_at(link);
  const auto rows = game::data::interact_actors();
  // A few of the table's actors round Link, one a door, each turned its own way, with a model box.
  std::vector<usize> pick;
  for (usize i = 0; i < rows.size(); i += rows.size() / 9 + 1)
    pick.push_back(i);
  for (usize i = 0; i < rows.size(); ++i)
    if (rows[i].door_radius > 0.0f) {
      pick.push_back(i);
      break;
    }
  int k = 0;
  for (const usize i : pick) {
    const f32 a = static_cast<f32>(k) * 0.71f, d = 1.5f + static_cast<f32>(k % 4) * 1.7f;
    const uptr actor = wd.actor(static_cast<std::string_view>(rows[i].actor),
                                {link.x + std::sin(a) * d, 0.1f * static_cast<f32>(k % 3), link.z + std::cos(a) * d},
                                1.3f * static_cast<f32>(k));
    if (k % 2)
      wd.w<std::array<f32, 6>>(actor + 0x3B8, {-0.4f, 0.0f, -0.3f, 0.5f, 1.8f, 0.35f});
    ++k;
  }
  game::set_active_env({&wd.mem, kMain, &build});

  auto& iv = features::interactview_feature();
  iv.shown = true;
  Hash h;
  for (int pass = 0; pass < 2; ++pass) {
    iv.on_frame(false);
    static render::Overlay3DList list{};
    list.clear();
    render::Overlay3D ov(list);
    ov.set_camera(test_camera());
    iv.on_overlay(ov);
    hash_list(h, list);
    FixedString<128> status;
    auto ss = status.sink();
    iv.status_text(ss);
    h.s(status.view());
  }
  iv.shown = false;
  iv.on_frame(false);

  // Every actor of the table: its parts, what A does, the labels.
  const uptr one = wd.actor("x", {link.x, 0.0f, link.z + 50.0f});
  const uptr name = wd.alloc(80);
  wd.w<uptr>(one + 0x20, name);
  usize doors = 0, zt = 0;
  for (const auto& row : rows) {
    std::array<char, 80> raw{};
    const std::string_view n = static_cast<std::string_view>(row.actor);
    std::memcpy(raw.data(), n.data(), n.size());
    wd.w(name, raw);
    assert(iv.has(one));
    FixedString<256> text;
    auto ts = text.sink();
    iv.actions(one, ts);
    for (u8 p = 0; p < features::InteractViewFeature::kParts; ++p) {
      const auto part = static_cast<features::InteractViewFeature::Part>(p);
      ts.push_back(iv.has_part(one, part) ? '+' : '-');
      iv.part_label(one, part, ts);
      ts.push_back('|');
    }
    doors += iv.is_door(one);
    zt += iv.has_part(one, features::InteractViewFeature::kZTarget);
    h.s(text.view());
  }
  std::printf("interactview: %zu actors, %zu doors, %zu z-target\n", rows.size(), doors, zt);
  for (const std::string_view n : {"", "A", "zzzz", "Npc_", "Obj_TBox"}) {
    std::array<char, 80> raw{};
    std::memcpy(raw.data(), n.data(), n.size());
    wd.w(name, raw);
    h.u(iv.has(one));
  }
  std::printf("interactview hash %#llx\n", static_cast<unsigned long long>(h.h));
  assert(h.h == 0x452771794a8a3734ull);
  game::set_active_env({});
}

}  // namespace

int main() {
  test_hitview(false);
  test_hitview(true);
  test_interactview();
  std::puts("test_hitview_interactview: ok");
  return 0;
}
