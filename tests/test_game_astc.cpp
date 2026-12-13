// Host tests for the ASTC 4x4 LDR block decoder: the pixels and results of many pseudo-random
// blocks (every block mode the bits select, valid or not), folded into one checksum.
#include <array>
#include <cassert>
#include <cstdio>

#include "game/astc.hpp"

using namespace gz;
using namespace gz::game;

namespace {

struct Totals {
  u64 hash = 0xCBF29CE484222325ull;  // FNV-1a over every result and pixel
  usize decoded = 0;
};

void fold(Totals& t, u8 byte) { t.hash = (t.hash ^ byte) * 0x100000001B3ull; }

Totals decode_many(usize count, u64 seed, u8 and0, u8 or0) {
  Totals t{};
  u64 x = seed;
  for (usize n = 0; n < count; ++n) {
    std::array<u8, 16> blk{};
    for (auto& b : blk) {
      x ^= x << 13;
      x ^= x >> 7;
      x ^= x << 17;
      b = static_cast<u8>(x >> 24);
    }
    blk[0] = static_cast<u8>((blk[0] & and0) | or0);
    std::array<u8, 64> rgba{};
    rgba.fill(0xA5);
    const bool ok = astc_decode_block_4x4(blk, rgba);
    t.decoded += ok ? 1u : 0u;
    fold(t, ok ? 1u : 0u);
    for (const u8 c : rgba)
      fold(t, c);
  }
  return t;
}

void check(const char* what, const Totals& t, usize decoded, u64 hash) {
  if (t.decoded != decoded || t.hash != hash)
    std::fprintf(stderr, "%s: decoded %zu hash 0x%016llX\n", what, t.decoded,
                static_cast<unsigned long long>(t.hash));
  assert(t.decoded == decoded);
  assert(t.hash == hash);
}

}  // namespace

int main() {
  // Any bits.
  check("random", decode_many(200000, 0x9E3779B97F4A7C15ull, 0xFF, 0x00), 19284,
        0x3D167433A99EFB91ull);
  // Grids of at most 4x4 in the first layout (low bits set, bits 2-3 clear, bit 7 clear).
  check("small grids", decode_many(200000, 0x0123456789ABCDEFull, 0x73, 0x01), 59889,
        0x2F408060CB3818AFull);
  std::printf("test_game_astc: all checks passed\n");
  return 0;
}
