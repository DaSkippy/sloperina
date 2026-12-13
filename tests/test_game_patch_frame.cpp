// Host tests for the stored Zstd frame game_patch serves: its blocks at the 128 KiB edges (one byte
// short of, exactly, one byte past a block and several blocks).
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

#include "game/game_patch.hpp"

using namespace gz;
using namespace gz::game;

namespace {

constexpr usize kBlock = 128 * 1024;

void check_frame(usize size) {
  std::vector<u8> data(size);
  for (usize i = 0; i < size; ++i)
    data[i] = static_cast<u8>((i * 7u) ^ (i >> 9));
  const GameBuf frame = game_patch_stored_frame(data);
  assert(frame);
  const usize blocks = size ? (size + kBlock - 1) / kBlock : 1;
  assert(frame.size() == 13 + blocks * 3 + size);
  const u8* f = frame.data();
  assert(f[0] == 0x28 && f[1] == 0xB5 && f[2] == 0x2F && f[3] == 0xFD && f[4] == 0xE0);
  u64 content = 0;
  for (int i = 0; i < 8; ++i)
    content |= static_cast<u64>(f[5 + i]) << (8 * i);
  assert(content == size);
  usize at = 13, done = 0;
  for (usize b = 0; b < blocks; ++b) {
    const u32 h = static_cast<u32>(f[at]) | static_cast<u32>(f[at + 1]) << 8 |
                  static_cast<u32>(f[at + 2]) << 16;
    const usize n = h >> 3;
    assert(((h >> 1) & 3u) == 0u);                  // stored
    assert((h & 1u) == (b + 1 == blocks ? 1u : 0u));  // last only at the end
    assert(n == (b + 1 == blocks ? size - done : kBlock));
    assert(n <= kBlock);
    assert(n == 0 || std::memcmp(f + at + 3, data.data() + done, n) == 0);
    at += 3 + n;
    done += n;
  }
  assert(at == frame.size() && done == size);
}

}  // namespace

int main() {
  for (const usize size : {usize{0}, usize{1}, kBlock - 1, kBlock, kBlock + 1, 2 * kBlock,
                           2 * kBlock + 5, 3 * kBlock - 1})
    check_frame(size);
  std::printf("test_game_patch_frame: all checks passed\n");
  return 0;
}
