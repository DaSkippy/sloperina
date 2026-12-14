// Host test for save management's numbers: the next archive number as set (kept from 1 to 999), as
// found from a folder's archives (the greatest names listed first, at most a list's worth), and the
// folders archive now then makes there.
#include <array>
#include <cassert>
#include <climits>
#include <cstdio>
#include <string>
#include <string_view>

#include "core/string.hpp"
#include "fakes/fake_fs.hpp"
#include "features/saves/savebackup.hpp"

using namespace gz;
using namespace gz::features;

namespace {

constexpr std::string_view kRoot = "ootgz:/sloperinaGZ/save-archives";

u32 commit_ok(const char*) noexcept { return 0; }

struct Hash {
  u64 h = 0xcbf29ce484222325ull;
  void s(std::string_view t) {
    for (const char c : t)
      h = (h ^ static_cast<u8>(c)) * 0x100000001b3ull;
    h = (h ^ 0xFFu) * 0x100000001b3ull;
  }
  void n(i64 v) {
    FixedString<32> t;
    t.cat(v);
    s(t.view());
  }
};

void dir(test::FakeFileSystem& fs, std::string_view rel, std::string_view name) {
  std::string path(kRoot);
  if (!rel.empty())
    path += "/" + std::string(rel);
  path += "/" + std::string(name);
  assert(fs.create_dir(path).has_value());
}

// The next number found in `rel` (looked for again: setting the folder forgets it).
i32 found(SaveBackupFeature& sb, test::FakeFileSystem& fs, std::string_view rel) {
  sb.set_archive_folder(rel);
  assert(sb.archive_folder() == rel);
  return sb.next_number(fs);
}

void test_set_next_number() {
  test::FakeFileSystem fs;
  assert(fs.mount());
  SaveBackupFeature sb;
  sb.set_commit_for_test(commit_ok);
  struct Case {
    i32 set, want;
  };
  constexpr std::array<Case, 12> kCases = {{{INT_MIN, 1},
                                            {-1000, 1},
                                            {-1, 1},
                                            {0, 1},
                                            {1, 1},
                                            {2, 2},
                                            {500, 500},
                                            {998, 998},
                                            {999, 999},
                                            {1000, 999},
                                            {123456, 999},
                                            {INT_MAX, 999}}};
  for (const Case& c : kCases) {
    sb.set_next_number(c.set);
    assert(sb.next_number(fs) == c.want);
  }
}

void test_found_numbers(Hash& h) {
  test::FakeFileSystem fs;
  assert(fs.mount());
  SaveBackupFeature sb;
  sb.set_commit_for_test(commit_ok);
  // nothing there: 1
  assert(found(sb, fs, "") == 1);
  assert(found(sb, fs, "none") == 1);
  // numbers as they're written: leading zeros, none, digits stopping at anything else
  for (const char* name : {"#003 - a", "#12 - b", "#0007", "x", "#abc", "#", "#5x9", "a#40"})
    dir(fs, "mixed", name);
  h.n(found(sb, fs, "mixed"));
  assert(found(sb, fs, "mixed") == 13);
  // a number too long stops growing past 100000; a file is no archive; a name of 96 or more is left out
  dir(fs, "big", "#99999999 - big");
  dir(fs, "big", "#0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000500");
  dir(fs, "big", "#0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000600");
  assert(fs.write_file(std::string(kRoot) + "/big/#777", std::span<const u8>{}).has_value());
  h.n(found(sb, fs, "big"));
  // more folders than a list holds: the greatest names kept (unpadded numbers sort by their digits)
  for (int i = 0; i < 300; ++i) {
    FixedString<16> name("#");
    name.cat(i);
    dir(fs, "many", name.view());
  }
  h.n(found(sb, fs, "many"));
  for (int i = 0; i < 300; ++i) {
    FixedString<32> name("#");
    name.cat(Pad{i, 3, '0'}, " - run");
    dir(fs, "padded", name.view());
  }
  h.n(found(sb, fs, "padded"));
  assert(found(sb, fs, "padded") == 300);

  // archive now there: "#NNN - <name>" (no calendar on the host), the number then up by one
  assert(fs.create_dir("save:/slot_00").has_value());
  assert(fs.write_file("save:/slot_00/caption.sav", std::span<const u8>{}).has_value());
  for (const char* rel : {"mixed", "big", "many", "padded"}) {
    sb.set_archive_folder(rel);
    for (const char* name : {"one", " a/b:c*d?e\"f<g>h|i. ", "", "a name much longer than thirty characters"}) {
      assert(sb.archive_now(fs, name, "save"));
      h.n(sb.next_number(fs));
    }
    auto d = fs.open_dir(std::string(kRoot) + "/" + rel, platform::OpenDirMode::Directories);
    assert(d.has_value());
    platform::DirEntry e{};
    while (fs.read_dir(*d, {&e, 1}).value_or(0) == 1)
      h.s(e.name_view());
    fs.close_dir(*d);
  }
}

}  // namespace

int main() {
  test_set_next_number();
  Hash h;
  test_found_numbers(h);
  std::printf("savebackup numbers hash %#llx\n", static_cast<unsigned long long>(h.h));
  std::fflush(stdout);
  assert(h.h == 0xa570dec994bff6ccull);
  std::puts("test_savebackup_numbers: ok");
  return 0;
}
