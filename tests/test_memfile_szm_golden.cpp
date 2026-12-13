// The .szm file format, byte for byte: a populated slot encodes to the golden file, the golden file
// decodes back to the same slot, and two hand-built files with older and odd records decode to
// what their goldens say. GZ_GOLDEN_WRITE=1 writes the golden files from this build instead of comparing,
// and the suite then fails, so that a write run is never taken for a pass.
#include <array>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include "features/saves/memfile.hpp"

using namespace gz;
using namespace gz::features;

namespace {

constexpr const char* kGoldenFull = "tests/golden/memfile_szm_full.szm";
constexpr const char* kGoldenLegacyA = "tests/golden/memfile_szm_legacy_a.szm";
constexpr const char* kGoldenLegacyB = "tests/golden/memfile_szm_legacy_b.szm";

bool g_write = false;

std::vector<u8> read_file(const char* path) {
  std::vector<u8> out;
  FILE* f = std::fopen(path, "rb");
  if (!f)
    return out;
  std::array<u8, 4096> buf{};
  usize n = 0;
  while ((n = std::fread(buf.data(), 1, buf.size(), f)) > 0)
    out.insert(out.end(), buf.data(), buf.data() + n);
  std::fclose(f);
  return out;
}

void write_file(const char* path, std::span<const u8> bytes) {
  FILE* f = std::fopen(path, "wb");
  assert(f);
  assert(std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size());
  std::fclose(f);
}

// The bytes match the golden file (or, writing, become it).
void check_golden(const char* path, std::span<const u8> bytes) {
  if (g_write) {
    write_file(path, bytes);
    std::printf("wrote %s (%zu bytes)\n", path, bytes.size());
    return;
  }
  const auto golden = read_file(path);
  if (golden.size() != bytes.size())
    std::printf("%s: %zu bytes, golden %zu\n", path, bytes.size(), golden.size());
  assert(golden.size() == bytes.size());
  for (usize i = 0; i < golden.size(); ++i) {
    if (golden[i] != bytes[i])
      std::printf("%s: byte %zu is %02x, golden %02x\n", path, i, bytes[i], golden[i]);
    assert(golden[i] == bytes[i]);
  }
}

u8 pattern(usize i, u8 seed) { return static_cast<u8>((i * 37u + seed) ^ (i >> 3)); }

MemfileBuf filled(MemfilePool& pool, usize n, u8 seed) {
  auto b = MemfileBuf::alloc(pool, n);
  assert(b);
  for (usize i = 0; i < n; ++i)
    b.data()[i] = pattern(i, seed);
  return b;
}

MemfileCucco make_cucco(u64 id, u32 hash, u8 flags, f32 base) {
  MemfileCucco c{};
  c.instance_id = id;
  c.name_hash = hash;
  c.flags = flags;
  c.model_fade_active = 1;
  c.model_vis_flags = 0x30;
  c.active_node = 125;
  c.home_pos = {base, base + 1.25f, base - 2.5f};
  c.counter_val = base * 0.5f;
  c.air_val = -1.0f;
  c.landing_water_count = 3;
  c.model_alpha = 0.25f;
  c.model_fade_step = 1.0f / 6.0f;
  c.model_fade_flags = 0x40C8u;
  c.water_1d0 = 0x0101u;
  c.water_190 = 1;
  c.water_depth = -0.75f;
  return c;
}

// Every section, every flag and every field set to something that isn't its default.
MemfileSlot make_slot(MemfilePool& pool) {
  MemfileSlot s{};
  s.occupied = true;
  s.map.assign("DekuTree_Dungeon");
  s.start.assign("StartPos_FromLostWoods_0123456789_abcdefghijklmnopqrstuvwxyz_ABCDE");  // cut at 63
  s.x = 1234.5678;
  s.y = -98.765;
  s.z = 0.000123;
  s.fx = -0.70710678;
  s.fz = 0.70710678;
  s.have_pos = s.have_life = s.have_magic = s.have_time = s.have_nayru = true;
  s.life = 47;
  s.magic = -3;
  s.nayru_left = 777.25f;
  s.nayru_total = 1200.0f;
  s.time_sec = 86399;
  s.is_child = false;

  s.save_buf = filled(pool, 200, 0x11);
  const u32 magic = kGdSaveMagic;
  std::memcpy(s.save_buf.data(), &magic, 4);

  s.s_scalars = MemfileBuf::alloc_array<SessionScalar>(pool, 4);
  assert(s.s_scalars);
  s.s_scalar_count = 4;
  auto* sc = s.s_scalars.as<SessionScalar>();
  sc[0] = SessionScalar{0x01020304u, static_cast<u8>(SessionKind::Int), 4, {0xFF, 0xFF, 0xFF, 0x7F}};
  sc[1] = SessionScalar{0xA0B0C0D0u, static_cast<u8>(SessionKind::Bool), 1, {1}};
  sc[2] = SessionScalar{0x0BADF00Du, static_cast<u8>(SessionKind::Vec3), 12, {}};
  for (usize i = 0; i < 12; ++i)
    sc[2].val[i] = pattern(i, 0x22);
  sc[3] = SessionScalar{0xFFFFFFFEu, static_cast<u8>(SessionKind::Uint), 4, {9, 8, 7, 6}};

  s.s_strs = MemfileBuf::alloc_array<SessionStr>(pool, 2);
  assert(s.s_strs);
  s.s_str_count = 2;
  auto* ss = s.s_strs.as<SessionStr>();
  ss[0] = SessionStr{0x13579BDFu, {}};
  std::memcpy(ss[0].val.data(), "KokiriForest", 13);
  ss[1] = SessionStr{0x2468ACE0u, {}};
  for (usize i = 0; i + 1 < kGdStrLen; ++i)
    ss[1].val[i] = static_cast<char>('a' + i % 26);

  s.have_camera = true;
  s.have_component = true;
  for (usize i = 0; i < kCameraBytes; ++i)
    s.camera[i] = pattern(i, 0x33);
  for (usize i = 0; i < kCameraCompHead; ++i)
    s.comp_head[i] = pattern(i, 0x44);
  for (usize i = 0; i < kCameraTurnBytes; ++i)
    s.comp_turn[i] = pattern(i, 0x55);
  s.view = {-1.5f, 2.25f, 3.125f, 400.0f, -5e-3f, 6e5f};
  s.camera_actions = 3;
  for (usize a = 0; a < 3; ++a) {
    s.action_vtable[a] = 0x01000000u + static_cast<u32>(a) * 0x10u;
    s.action_node_idx[a] = static_cast<u16>(a * 100u + 1u);
    for (usize i = 0; i < kActionBytes; ++i)
      s.action[a][i] = pattern(i, static_cast<u8>(0x66 + a));
  }
  // Beyond camera_actions: never written.
  s.action_vtable[3] = 0xDEADDEADu;

  s.have_actors = true;
  s.actors_truncated = true;
  s.actors = MemfileBuf::alloc_array<MemfileActor>(pool, 3);
  assert(s.actors);
  s.actor_count = 3;
  auto* ac = s.actors.as<MemfileActor>();
  for (u32 a = 0; a < 3; ++a) {
    ac[a] = MemfileActor{};
    ac[a].instance_id = 0x1111222233334444ull * (a + 1);
    ac[a].name_hash = 0x9E3779B9u ^ a;
    ac[a].pos = {10.0f * a, -20.5f, 30.25f + a};
    ac[a].rot = {1, 0, 0, 0, 0.5f, -0.5f, 0, 0.5f, 0.5f};
    ac[a].life = -1 + static_cast<i32>(a);
    ac[a].max_life = 99;
    ac[a].state = static_cast<u8>(4 + a);
    ac[a].flags = static_cast<u8>(kActorFLife | (a == 1 ? kActorFDead : 0) | kActorFEnemy | kActorFBb);
    ac[a].pad = {0xEE, 0xEF};  // not in the file
    ac[a].bb_off = a * 10u;
    ac[a].bb_len = 10u;
  }
  s.actor_bb = filled(pool, 30, 0x77);

  s.cuccos = MemfileBuf::alloc_array<MemfileCucco>(pool, 2);
  assert(s.cuccos);
  s.cucco_count = 2;
  auto* cu = s.cuccos.as<MemfileCucco>();
  cu[0] = make_cucco(0x5555666677778888ull, 0xC0FFEE00u, kCuccoFHome | kCuccoFDrown | kCuccoFFade | kCuccoFWater,
                     7.5f);
  cu[1] = make_cucco(0x0102030405060708ull, 0xC0FFEE01u, kCuccoFHome, -3.0f);
  cu[1].pad0 = 0xAB;  // not in the file
  cu[1].pad1 = 0xCDEF;
  cu[1].pad2 = 0x12;

  s.held.valid = true;
  s.held.instance_id = 0x5555666677778888ull;
  s.held.name_hash = 0xC0FFEE00u;
  std::memcpy(s.held.pack_name.data(), "Animal_Cucco_Golden", 20);
  s.held.pos = {1.0f, 2.0f, 3.0f};
  s.held.rot = {0, 0, 1, 0, 1, 0, -1, 0, 0};
  s.held.life = 4;
  s.held.max_life = 8;
  s.held.flags = kHeldFLife | kHeldFCucco;
  s.held.actor_bb = filled(pool, 21, 0x88);
  s.held.ai_bb = filled(pool, 9, 0x99);
  s.held.cucco = cu[0];

  s.have_vel = s.have_fall = s.have_savepos = s.have_restart = s.have_rng = s.have_void_ring = true;
  s.vel = {0.5f, -9.8f, 1e-6f};
  s.fall = {1, 2, 3, 4, 5, 6.5f};
  for (usize i = 0; i < kSavePosSlotBytes; ++i) {
    s.savepos_a[i] = pattern(i, 0xA1);
    s.savepos_b[i] = pattern(i, 0xB2);
  }
  for (usize i = 0; i < kPlayerRestartBytes; ++i)
    s.player_restart[i] = pattern(i, 0xC3);
  s.rng = {0x12345678u, 0x9ABCDEF0u, 0x0FEDCBA9u, 0x87654321u};
  s.void_ring_hit = 1;
  s.void_ring_point = {100.0f, 5.0f, -200.0f};
  s.void_ring_origin = {96.0f, 0.0f, -204.0f};
  s.void_ring_cell = {2, -1, -4};
  s.void_ring_face = 63;
  s.void_ring_phase = 9;
  return s;
}

bool bufs_equal(const MemfileBuf& a, const MemfileBuf& b) {
  if (static_cast<bool>(a) != static_cast<bool>(b) || a.size() != b.size())
    return false;
  return a.size() == 0 || std::memcmp(a.data(), b.data(), a.size()) == 0;
}

void check_cucco(const MemfileCucco& a, const MemfileCucco& b) {
  assert(a.instance_id == b.instance_id && a.name_hash == b.name_hash && a.flags == b.flags);
  assert(a.model_fade_active == b.model_fade_active && a.model_vis_flags == b.model_vis_flags);
  assert(a.active_node == b.active_node && a.home_pos == b.home_pos && a.counter_val == b.counter_val);
  assert(a.air_val == b.air_val && a.landing_water_count == b.landing_water_count);
  assert(a.model_alpha == b.model_alpha && a.model_fade_step == b.model_fade_step);
  assert(a.model_fade_flags == b.model_fade_flags);
  assert(a.water_1d0 == b.water_1d0 && a.water_190 == b.water_190 && a.water_depth == b.water_depth);
}

// What a decode of `src`'s encoding gives back: every field the file holds.
void check_decoded(const MemfileSlot& d, const MemfileSlot& s) {
  assert(d.occupied && d.map == s.map.view() && d.start == s.start.view());
  assert(d.x == s.x && d.y == s.y && d.z == s.z && d.fx == s.fx && d.fz == s.fz);
  assert(d.have_pos == s.have_pos && d.have_life == s.have_life && d.have_magic == s.have_magic);
  assert(d.have_time == s.have_time && d.have_nayru == s.have_nayru);
  assert(d.life == s.life && d.magic == s.magic && d.nayru_left == s.nayru_left && d.nayru_total == s.nayru_total);
  assert(d.time_sec == s.time_sec && d.is_child == s.is_child);
  assert(bufs_equal(d.save_buf, s.save_buf));

  assert(d.s_scalar_count == s.s_scalar_count);
  for (u32 i = 0; i < d.s_scalar_count; ++i) {
    const auto& a = d.s_scalars.as<SessionScalar>()[i];
    const auto& b = s.s_scalars.as<SessionScalar>()[i];
    assert(a.hash == b.hash && a.kind == b.kind && a.width == b.width && a.val == b.val);
  }
  assert(d.s_str_count == s.s_str_count);
  for (u32 i = 0; i < d.s_str_count; ++i) {
    const auto& a = d.s_strs.as<SessionStr>()[i];
    const auto& b = s.s_strs.as<SessionStr>()[i];
    assert(a.hash == b.hash && a.val == b.val);
  }

  assert(d.have_camera == s.have_camera && d.have_component == s.have_component);
  assert(d.camera == s.camera && d.comp_head == s.comp_head && d.comp_turn == s.comp_turn && d.view == s.view);
  assert(d.camera_actions == s.camera_actions);
  for (usize a = 0; a < static_cast<usize>(d.camera_actions); ++a) {
    assert(d.action_vtable[a] == s.action_vtable[a] && d.action_node_idx[a] == s.action_node_idx[a]);
    assert(d.action[a] == s.action[a]);
  }

  assert(d.have_actors == s.have_actors && d.actors_truncated == s.actors_truncated);
  assert(d.actor_count == s.actor_count);
  for (u32 i = 0; i < d.actor_count; ++i) {
    const auto& a = d.actors.as<MemfileActor>()[i];
    const auto& b = s.actors.as<MemfileActor>()[i];
    assert(a.instance_id == b.instance_id && a.name_hash == b.name_hash && a.pos == b.pos && a.rot == b.rot);
    assert(a.life == b.life && a.max_life == b.max_life && a.state == b.state && a.flags == b.flags);
    assert(a.bb_off == b.bb_off && a.bb_len == b.bb_len);
  }
  assert(bufs_equal(d.actor_bb, s.actor_bb));
  assert(d.cucco_count == s.cucco_count);
  for (u32 i = 0; i < d.cucco_count; ++i)
    check_cucco(d.cuccos.as<MemfileCucco>()[i], s.cuccos.as<MemfileCucco>()[i]);

  assert(d.held.valid == s.held.valid);
  if (d.held.valid) {
    assert(d.held.instance_id == s.held.instance_id && d.held.name_hash == s.held.name_hash);
    assert(d.held.pack_name == s.held.pack_name && d.held.pos == s.held.pos && d.held.rot == s.held.rot);
    assert(d.held.life == s.held.life && d.held.max_life == s.held.max_life && d.held.flags == s.held.flags);
    assert(bufs_equal(d.held.actor_bb, s.held.actor_bb) && bufs_equal(d.held.ai_bb, s.held.ai_bb));
    if (d.held.flags & kHeldFCucco)
      check_cucco(d.held.cucco, s.held.cucco);
  }

  assert(d.have_vel == s.have_vel && d.have_fall == s.have_fall && d.have_savepos == s.have_savepos);
  assert(d.have_restart == s.have_restart && d.have_rng == s.have_rng && d.have_void_ring == s.have_void_ring);
  assert(d.vel.x == s.vel.x && d.vel.y == s.vel.y && d.vel.z == s.vel.z && d.fall == s.fall);
  assert(d.savepos_a == s.savepos_a && d.savepos_b == s.savepos_b && d.player_restart == s.player_restart);
  assert(d.rng == s.rng && d.void_ring_hit == s.void_ring_hit && d.void_ring_point == s.void_ring_point);
  assert(d.void_ring_origin == s.void_ring_origin && d.void_ring_cell == s.void_ring_cell);
  assert(d.void_ring_face == s.void_ring_face && d.void_ring_phase == s.void_ring_phase);
}

// --- hand-built files ---------------------------------------------------------------------------

struct FileBuilder {
  std::vector<u8> body;

  template <typename T>
  void put(const T& v) {
    const u8* p = reinterpret_cast<const u8*>(&v);
    body.insert(body.end(), p, p + sizeof(T));
  }
  void put_bytes(usize n, u8 seed) {
    for (usize i = 0; i < n; ++i)
      body.push_back(pattern(i, seed));
  }
  void put_text(std::string_view s, usize width) {
    for (usize i = 0; i < width; ++i)
      body.push_back(i < s.size() ? static_cast<u8>(s[i]) : 0);
  }
  usize begin(u32 tag) {
    put(tag);
    put(u32{0});
    return body.size();
  }
  void end(usize at) {
    const u32 n = static_cast<u32>(body.size() - at);
    std::memcpy(body.data() + at - 4, &n, 4);
  }
  // A sized block of `n` pattern bytes.
  void put_blob(u32 n, u8 seed) {
    put(n);
    put_bytes(n, seed);
  }

  std::vector<u8> file(std::string_view game, std::string_view map, i8 child) const {
    std::vector<u8> out(164, 0);
    std::memcpy(out.data(), "SZMF", 4);
    const u16 format = 2, head = 164;
    const u32 size = static_cast<u32>(body.size());
    const u32 crc = szm_crc32(body);
    std::memcpy(out.data() + 4, &format, 2);
    std::memcpy(out.data() + 6, &head, 2);
    std::memcpy(out.data() + 8, &size, 4);
    std::memcpy(out.data() + 12, &crc, 4);
    out[16] = static_cast<u8>(child);
    std::memcpy(out.data() + 20, game.data(), game.size());
    std::memcpy(out.data() + 68, map.data(), map.size());
    out.insert(out.end(), body.begin(), body.end());
    return out;
  }
};

void put_game_data(FileBuilder& f, usize n) {
  const usize at = f.begin(szm::kGameData);
  f.put(kGdSaveMagic);
  f.put_bytes(n - 4, 0x5A);
  f.end(at);
}

void put_state(FileBuilder& f, u8 flags, u32 time_sec, i32 child) {
  const usize at = f.begin(szm::kState);
  f.put_text("StartPos_Legacy", kGdStrLen);
  f.put(1.0);
  f.put(2.0);
  f.put(-3.0);
  f.put(0.0);
  f.put(1.0);
  f.put(flags);
  f.put(i32{12});
  f.put(i32{24});
  f.put(5.0f);
  f.put(10.0f);
  f.put(time_sec);
  f.put(child);
  f.end(at);
}

void put_actor(FileBuilder& f, u32 record, u64 id, u8 flags, u32 i) {
  const usize start = f.body.size();
  f.put(id);
  for (u32 k = 0; k < 3; ++k)
    f.put(static_cast<f32>(i) + 0.5f * static_cast<f32>(k));
  for (u32 k = 0; k < 9; ++k)
    f.put(k % 4 == 0 ? 1.0f : 0.0f);
  f.put(static_cast<i32>(i));
  f.put(i32{40});
  f.put(static_cast<u8>(i & 0xFFu));
  f.put(flags);
  if (record >= 70u)
    f.put(0xAB000000u + i);
  if (record >= 78u) {
    f.put(i * 4u);
    f.put(4u);
  }
  while (f.body.size() - start < record)
    f.body.push_back(0xCC);
}

void put_cucco(FileBuilder& f, u32 record, u64 id, u8 flags, u32 i) {
  const usize start = f.body.size();
  f.put(id);
  f.put(0x77000000u + i);
  f.put(flags);
  f.put(u8{1});
  f.put(u8{0x10});
  f.put(u8{0xEE});  // padding
  f.put(u16{77});
  f.put(u16{0xEEEE});  // padding
  f.put(1.0f + static_cast<f32>(i));
  f.put(2.0f);
  f.put(3.0f);
  f.put(4.5f);
  f.put(0.25f);
  f.put(i32{2});
  f.put(0.75f);
  f.put(0.125f);
  f.put(0x0Cu);
  if (record >= 64u) {
    f.put(u16{0x0101});
    f.put(u8{1});
    f.put(u8{0xEE});
    f.put(-2.5f);
  }
  while (f.body.size() - start < record)
    f.body.push_back(0xDD);
}

// Older records (actors of 70 bytes, Cuccos of 56), scalars and strings with odd records and
// entries the decoder drops, sections seen twice, an unknown section, values put right on load.
std::vector<u8> legacy_a() {
  FileBuilder f;
  {  // an unknown section first
    const usize at = f.begin(szm_tag('Z', 'Z', 'Z', 'Z'));
    f.put_bytes(7, 0x01);
    f.end(at);
  }
  put_game_data(f, 48);
  {  // SSCL, 20-byte records: an int, a string kind (dropped), kind 9 (dropped), a vector, a bool
     // with the wrong width (dropped), an enum
    const usize at = f.begin(szm::kScalars);
    f.put(20u);
    const auto scalar = [&](u32 hash, u8 kind, u8 width) {
      f.put(hash);
      f.put(kind);
      f.put(width);
      f.put_bytes(12, static_cast<u8>(hash));
      f.put(u16{0xFFFF});
    };
    scalar(0x10u, static_cast<u8>(SessionKind::Int), 4);
    scalar(0x20u, static_cast<u8>(SessionKind::Str), static_cast<u8>(kGdStrLen));
    scalar(0x30u, 9, 4);
    scalar(0x40u, static_cast<u8>(SessionKind::Vec3), 12);
    scalar(0x50u, static_cast<u8>(SessionKind::Bool), 4);
    scalar(0x60u, static_cast<u8>(SessionKind::Enum), 4);
    f.body.push_back(0x99);  // a part record: not counted
    f.end(at);
  }
  {  // a second SSCL: ignored
    const usize at = f.begin(szm::kScalars);
    f.put(18u);
    f.put_bytes(18, 0x02);
    f.end(at);
  }
  {  // SSTR, 70-byte records, the text not NUL-ended
    const usize at = f.begin(szm::kStrings);
    f.put(70u);
    for (u32 i = 0; i < 2; ++i) {
      f.put(0x7000u + i);
      for (usize k = 0; k < kGdStrLen; ++k)
        f.body.push_back(static_cast<u8>('A' + (k + i) % 26));
      f.put(u16{0x4242});
    }
    f.end(at);
  }
  put_state(f, szm::kStatePos | szm::kStateLife | szm::kStateTime | szm::kStateNayru, 90000, 5);
  {  // CAMR with two actions
    const usize at = f.begin(szm::kCamera);
    f.put(szm::kCamComponent);
    f.put_blob(static_cast<u32>(kCameraBytes), 0x31);
    f.put_blob(static_cast<u32>(kCameraCompHead), 0x32);
    f.put_blob(static_cast<u32>(kCameraTurnBytes), 0x33);
    for (u32 k = 0; k < 6; ++k)
      f.put(static_cast<f32>(k) * 1.5f);
    f.put(u8{2});
    for (u32 a = 0; a < 2; ++a) {
      const usize entry = f.body.size();
      f.put(u32{0});
      f.put(0x00ABC000u + a);
      f.put(static_cast<u16>(a + 5));
      f.put_blob(static_cast<u32>(kActionBytes), static_cast<u8>(0x40 + a));
      const u32 n = static_cast<u32>(f.body.size() - entry - 4);
      std::memcpy(f.body.data() + entry, &n, 4);
    }
    f.end(at);
  }
  {  // ACTR, 70-byte records: no blackboard (its flag dropped); one ID that isn't valid
    const usize at = f.begin(szm::kActors);
    f.put(u8{0});
    f.put(70u);
    put_actor(f, 70, 0xAAAA000000000001ull, kActorFLife | kActorFBb, 1);
    put_actor(f, 70, 0xFFFFFFFFull, kActorFLife, 2);
    put_actor(f, 70, 0xAAAA000000000003ull, kActorFDead | kActorFEnemy, 3);
    f.end(at);
  }
  {  // a second ACTR: ignored
    const usize at = f.begin(szm::kActors);
    f.put(u8{1});
    f.put(78u);
    put_actor(f, 78, 0xBBBB000000000001ull, 0, 9);
    f.end(at);
  }
  {
    const usize at = f.begin(szm::kActorBb);
    f.put_bytes(10, 0x61);
    f.end(at);
  }
  {  // CUCO, 56-byte records: no water contact (its flag dropped); one ID of all ones
    const usize at = f.begin(szm::kCucco);
    f.put(56u);
    put_cucco(f, 56, 0xCCCC000000000001ull, kCuccoFHome | kCuccoFWater, 1);
    put_cucco(f, 56, ~u64{0}, kCuccoFHome, 2);
    f.end(at);
  }
  {  // HELD, not a Cucco, an empty AI blackboard
    const usize at = f.begin(szm::kHeld);
    f.put(kHeldFLife);
    f.put(0xDDDD000000000001ull);
    f.put(0x12121212u);
    f.put_text("Obj_Pot_Legacy", kHeldNameLen);
    for (u32 k = 0; k < 12; ++k)
      f.put(static_cast<f32>(k) - 3.0f);
    f.put(i32{1});
    f.put(i32{2});
    f.put_blob(3, 0x71);
    f.put(u32{0});
    f.end(at);
  }
  {  // XTRA: no random state (all zero), a ring hit of 3 and phase of 23
    const usize at = f.begin(szm::kExtra);
    f.put(static_cast<u8>(szm::kExtraVel | szm::kExtraRng | szm::kExtraVoidRing | szm::kExtraRestart));
    f.put(1.0f);
    f.put(2.0f);
    f.put(3.0f);
    for (u32 k = 0; k < 6; ++k)
      f.put(static_cast<f32>(k));
    f.put_bytes(kSavePosSlotBytes, 0x81);
    f.put_bytes(kSavePosSlotBytes, 0x82);
    f.put_bytes(kPlayerRestartBytes, 0x83);
    for (u32 k = 0; k < 4; ++k)
      f.put(u32{0});
    f.put(u8{3});
    for (u32 k = 0; k < 6; ++k)
      f.put(static_cast<f32>(k) * 10.0f);
    for (u32 k = 0; k < 3; ++k)
      f.put(static_cast<i32>(k) - 1);
    f.put(i32{-7});
    f.put(23u);
    f.end(at);
  }
  return f.file("1.1.1", "Legacy_Map_A", 5);
}

// Actors of 66 bytes, 260 of them (cut to 256); Cuccos of 64 bytes, 40 of them (cut to 32);
// a camera with too many actions (dropped); a held Cucco whose Cucco part is cut short; an XTRA
// that stops after the fall heights.
std::vector<u8> legacy_b() {
  FileBuilder f;
  put_state(f, szm::kStateMagic, 100, 1);
  put_game_data(f, 16);
  {
    const usize at = f.begin(szm::kCamera);
    f.put(static_cast<u8>(szm::kCamState | szm::kCamComponent));
    f.put_blob(static_cast<u32>(kCameraBytes), 0x91);
    f.put_blob(static_cast<u32>(kCameraCompHead), 0x92);
    f.put_blob(static_cast<u32>(kCameraTurnBytes), 0x93);
    for (u32 k = 0; k < 6; ++k)
      f.put(1.0f);
    f.put(static_cast<u8>(kCameraActionsMax + 1));
    f.end(at);
  }
  {
    const usize at = f.begin(szm::kActors);
    f.put(u8{0});
    f.put(66u);
    for (u32 i = 0; i < 260; ++i)
      put_actor(f, 66, 0x4000000000000000ull + i, static_cast<u8>(i & 0x0Fu), i);
    f.end(at);
  }
  {
    const usize at = f.begin(szm::kCucco);
    f.put(64u);
    for (u32 i = 0; i < 40; ++i)
      put_cucco(f, 64, 0x5000000000000000ull + i, kCuccoFHome | kCuccoFWater, i);
    f.end(at);
  }
  {
    const usize at = f.begin(szm::kHeld);
    f.put(static_cast<u8>(kHeldFCucco));
    f.put(u64{0});
    f.put(u32{0});
    f.put_text("Animal_Cucco", kHeldNameLen);
    for (u32 k = 0; k < 12; ++k)
      f.put(0.5f);
    f.put(i32{0});
    f.put(i32{0});
    f.put(u32{0});
    f.put_blob(2, 0xA1);
    f.put(u8{kCuccoFWater});  // then the section ends
    f.end(at);
  }
  {
    const usize at = f.begin(szm::kExtra);
    f.put(static_cast<u8>(0xFF));
    f.put(4.0f);
    f.put(5.0f);
    f.put(6.0f);
    for (u32 k = 0; k < 6; ++k)
      f.put(static_cast<f32>(k) + 0.25f);
    f.end(at);
  }
  return f.file("1.1.1", "Legacy_Map_B", 0);
}

}  // namespace

int main() {
  const char* write = std::getenv("GZ_GOLDEN_WRITE");
  g_write = write && write[0] == '1';
  static MemfilePool pool;
  pool.reset();
  const usize initial_free = pool.free_bytes();

  {  // A populated slot: encode, compare, decode, compare, encode again.
    MemfileSlot src = make_slot(pool);
    auto enc = encode_szm_alloc(src, "golden_name_that_is_longer_than_thirty_two_chars", "1.1.1",
                                "0.0.18 (v0.0.18-golden)", pool);
    assert(enc.has_value());
    check_golden(kGoldenFull, enc->span());

    // The fixed-buffer form gives the same bytes, and refuses a buffer one byte short.
    std::vector<u8> fixed(enc->size());
    auto n = encode_szm(src, "golden_name_that_is_longer_than_thirty_two_chars", "1.1.1",
                        "0.0.18 (v0.0.18-golden)", fixed);
    assert(n.has_value() && *n == enc->size());
    assert(std::memcmp(fixed.data(), enc->data(), fixed.size()) == 0);
    auto short_n = encode_szm(src, "golden_name_that_is_longer_than_thirty_two_chars", "1.1.1",
                              "0.0.18 (v0.0.18-golden)", std::span<u8>(fixed).first(fixed.size() - 1));
    assert(!short_n.has_value() && short_n.error() == SzmError::BufferTooSmall);

    const auto golden = g_write ? std::vector<u8>(enc->data(), enc->data() + enc->size()) : read_file(kGoldenFull);
    MemfileSlot dst{};
    assert(decode_szm(golden, dst, "1.1.1", pool).has_value());
    MemfileSlot expect = make_slot(pool);
    expect.start.assign(src.start.view().substr(0, kGdStrLen - 1));
    check_decoded(dst, expect);
    auto again = encode_szm_alloc(dst, "golden_name_that_is_longer_than_thirty_two_chars", "1.1.1",
                                  "0.0.18 (v0.0.18-golden)", pool);
    assert(again.has_value() && again->size() == golden.size());
    assert(std::memcmp(again->data(), golden.data(), golden.size()) == 0);
    // Any game version is taken when none is expected.
    MemfileSlot any{};
    assert(decode_szm(golden, any, "", pool).has_value() && any.occupied);
  }
  assert(pool.free_bytes() == initial_free);

  {  // Hand-built older files: what they decode to, and that decode's own encoding.
    const auto a = legacy_a();
    MemfileSlot da{};
    assert(decode_szm(a, da, "1.1.1", pool).has_value());
    assert(da.map == "Legacy_Map_A" && da.start == "StartPos_Legacy" && !da.is_child.has_value());
    assert(da.have_pos && da.have_life && !da.have_magic && !da.have_time && da.have_nayru);
    assert(da.time_sec == 90000 && da.save_buf.size() == 48);
    assert(da.s_scalar_count == 3 && da.s_str_count == 2);
    assert(da.s_scalars.as<SessionScalar>()[1].hash == 0x40u && da.s_scalars.as<SessionScalar>()[2].hash == 0x60u);
    assert(da.s_strs.as<SessionStr>()[1].val[kGdStrLen - 1] == '\0');
    assert(!da.have_camera && da.have_component && da.camera_actions == 2 && da.action_node_idx[1] == 6);
    assert(da.have_actors && !da.actors_truncated && da.actor_count == 2);
    assert(da.actors.as<MemfileActor>()[0].flags == kActorFLife);
    assert(da.actors.as<MemfileActor>()[0].name_hash == 0xAB000001u);
    assert(da.actors.as<MemfileActor>()[1].instance_id == 0xAAAA000000000003ull);
    assert(da.actor_bb.size() == 10 && da.cucco_count == 1);
    assert(da.cuccos.as<MemfileCucco>()[0].flags == kCuccoFHome && da.cuccos.as<MemfileCucco>()[0].water_depth == 0);
    assert(da.held.valid && da.held.actor_bb.size() == 3 && !da.held.ai_bb && da.held.flags == kHeldFLife);
    assert(da.have_vel && !da.have_fall && da.have_restart && !da.have_rng && da.have_void_ring);
    assert(da.void_ring_hit == 1 && da.void_ring_phase == 3);
    auto ea = encode_szm_alloc(da, "legacy_a", "1.1.1", "0.0.18", pool);
    assert(ea.has_value());
    check_golden(kGoldenLegacyA, ea->span());

    const auto b = legacy_b();
    MemfileSlot db{};
    assert(decode_szm(b, db, "1.1.1", pool).has_value());
    assert(db.map == "Legacy_Map_B" && db.is_child == true && db.have_magic && !db.have_pos);
    assert(!db.have_camera && db.camera_actions == 0);
    assert(db.have_actors && db.actors_truncated && db.actor_count == 256);
    assert(db.actors.as<MemfileActor>()[255].instance_id == 0x4000000000000000ull + 255);
    assert(db.actors.as<MemfileActor>()[7].name_hash == 0 && db.actors.as<MemfileActor>()[7].flags == 7);
    assert(db.cucco_count == kMemfileCuccosMax);
    assert(db.cuccos.as<MemfileCucco>()[31].water_depth == -2.5f);
    assert(db.cuccos.as<MemfileCucco>()[31].flags == (kCuccoFHome | kCuccoFWater));
    assert(db.held.valid && (db.held.flags & kHeldFCucco) == 0 && !db.held.actor_bb && db.held.ai_bb.size() == 2);
    assert(db.have_vel && db.have_fall && !db.have_savepos && !db.have_restart && !db.have_void_ring);
    assert(db.fall[5] == 5.25f);
    auto eb = encode_szm_alloc(db, "legacy_b", "1.1.1", "0.0.18", pool);
    assert(eb.has_value());
    check_golden(kGoldenLegacyB, eb->span());

    // The hand-built files themselves, so a change to them shows.
    if (g_write) {
      std::printf("legacy a %zu bytes crc %08x, legacy b %zu bytes crc %08x\n", a.size(),
                  static_cast<unsigned>(szm_crc32(a)), b.size(), static_cast<unsigned>(szm_crc32(b)));
    }
    assert(a.size() == 4651u && szm_crc32(a) == 0xD1C9DE2Eu);
    assert(b.size() == 22381u && szm_crc32(b) == 0xEBFDF87Cu);
  }
  assert(pool.free_bytes() == initial_free);

  if (g_write) {
    std::printf("test_memfile_szm_golden: GZ_GOLDEN_WRITE is set: wrote the golden files, compared nothing; "
                "failing\n");
    return 1;
  }
  std::printf("test_memfile_szm_golden: all checks passed\n");
  return 0;
}
