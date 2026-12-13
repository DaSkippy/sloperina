// The real SD adapter (src/platform/fs.cpp) against a fake SDK (nn::fs, the sdk module's exports) and a
// fake kaiHEN filesystem service answering sd_ipc_call. Nothing touches the disk. The IPC wire format
// itself is test_sd_ipc's.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>

#include "fakes/fake_got.hpp"
#include "platform/fs.hpp"
#include "platform/nn_sdk.hpp"
#include "platform/sd_ipc.hpp"

using namespace gz;
using namespace gz::platform;

static_assert(sizeof(DirEntry) == 0x310, "nn::fs::DirectoryEntry is 0x310 bytes");

namespace {

unsigned calls, closes, native_calls, normal_mounts, debug_mounts, service_lookups;
u32 fail_command = UINT32_MAX, native_mount = 7, debug_mount = 7;
bool exists, have_sdk = true, have_service = true;
unsigned char contents[256];
usize file_size_value;
u32 last_write_option = 0xFFFFFFFFu;
std::string last_ipc_path, last_native_path;

u32 get_service(u32* out, const char* name, usize length) {
  assert(std::string_view(name, length) == "ldr:ro" && length == 6);
  *out = 10;
  return 0;
}
u32 native_open_dir(nn::fs::DirectoryHandle* d, const char* path, int mode) {
  native_calls++;
  last_native_path = path;
  d->handle = reinterpret_cast<void*>(4);
  return 0;
}
u32 native_read_dir(i64* count, DirEntry* e, nn::fs::DirectoryHandle d, i64 max) {
  assert(d.handle == reinterpret_cast<void*>(4) && max == 1);
  native_calls++;
  *count = 1;
  e->type = DirEntryType::Directory;
  return 0;
}
void native_close_dir(nn::fs::DirectoryHandle d) {
  assert(d.handle == reinterpret_cast<void*>(4));
  native_calls++;
}
u32 native_delete_tree(const char* path) {
  native_calls++;
  last_native_path = path;
  return 123;
}

uptr module_of(uptr addr) noexcept {
  assert(addr == reinterpret_cast<uptr>(&nn::fs::OpenFile));
  return have_sdk ? 1 : 0;
}
void* export_symbol(uptr module, std::string_view symbol) noexcept {
  assert(module == 1);
  if (symbol.find("GetServiceHandle") != std::string_view::npos) {
    service_lookups++;
    return have_service ? reinterpret_cast<void*>(&get_service) : nullptr;
  }
  if (symbol.find("OpenDirectory") != std::string_view::npos)
    return reinterpret_cast<void*>(&native_open_dir);
  if (symbol.find("ReadDirectory") != std::string_view::npos)
    return reinterpret_cast<void*>(&native_read_dir);
  if (symbol.find("CloseDirectory") != std::string_view::npos)
    return reinterpret_cast<void*>(&native_close_dir);
  if (symbol.find("DeleteDirectoryRecursively") != std::string_view::npos)
    return reinterpret_cast<void*>(&native_delete_tree);
  return nullptr;
}

}  // namespace

// The kaiHEN chain: ldr:ro (10) -> homebrew (11) -> FS root (12) -> SD filesystem (13); files open as 14,
// directories as 15.
namespace gz::platform {

void sd_ipc_close(u32 handle) noexcept {
  if (handle)
    closes++;
}

u32 sd_ipc_call(u32 h, const SdIpcRequest& r) noexcept {
  calls++;
  if (r.command == fail_command)
    return 99;
  if (h == 10) {
    assert(r.pid && r.input_size == 8);
    if (r.command == 4) {
      assert(r.copy_handle == 0xFFFF8001u);
      return 0;
    }
    assert(r.command == 65004 && r.copy_out);
    *r.out_handle = 11;
    return 0;
  }
  if (h == 11) {
    assert(r.command == 16 && r.copy_out);
    *r.out_handle = 12;
    return 0;
  }
  if (h == 12) {
    assert(r.command == 18 && !r.copy_out);
    *r.out_handle = 13;
    return 0;
  }
  if (h == 13) {
    assert(r.path && std::strlen(r.path) < 0x301);
    last_ipc_path = r.path;
    if (r.command == 0) {
      if (exists)
        return 88;
      std::memcpy(&file_size_value, static_cast<const char*>(r.input) + 8, 8);
      assert(file_size_value <= sizeof(contents));
      exists = true;
      return 0;
    }
    if (r.command == 1) {
      exists = false;
      return 0;
    }
    if (r.command == 2 || r.command == 4)
      return 0;
    assert(r.command == 8 || r.command == 9);
    *r.out_handle = r.command == 8 ? 14 : 15;
    return 0;
  }
  if (h == 14) {
    if (r.command == 4) {
      const i64 size = static_cast<i64>(file_size_value);
      std::memcpy(r.output, &size, sizeof(size));
      return 0;
    }
    u64 offset;
    std::memcpy(&offset, static_cast<const char*>(r.input) + 8, 8);
    assert(r.buffer_size + offset <= sizeof(contents) && r.nonsecure);
    if (r.command == 1) {
      assert(!r.receive);
      std::memcpy(&last_write_option, r.input, 4);
      std::memcpy(contents + offset, r.buffer, r.buffer_size);
    } else {
      assert(r.command == 0 && r.receive);
      std::memcpy(r.buffer, contents + offset, r.buffer_size);
      const u64 got = r.buffer_size;
      std::memcpy(r.output, &got, sizeof(got));
    }
    return 0;
  }
  assert(h == 15 && r.receive && !r.nonsecure);
  assert(r.buffer_size == sizeof(DirEntry));
  const i64 one = 1;
  std::memcpy(r.output, &one, sizeof(one));
  auto* entry = static_cast<DirEntry*>(r.buffer);
  *entry = DirEntry{};
  std::strcpy(entry->name, "settings.ini");
  entry->type = DirEntryType::File;
  entry->size = 12;
  return 0;
}

}  // namespace gz::platform

// The SDK's own calls: the mounts answer native_mount / debug_mount; everything else fails with 123.
namespace nn::fs {
gz::u32 MountSdCard(const char* name) {
  assert(std::string_view(name) == gz::platform::kSdMount);
  normal_mounts++;
  return native_mount;
}
gz::u32 MountSdCardForDebug(const char* name) {
  assert(std::string_view(name) == gz::platform::kSdMount);
  debug_mounts++;
  return debug_mount;
}
gz::u32 CreateDirectory(const char* path) {
  native_calls++;
  last_native_path = path;
  return 123;
}
gz::u32 CreateFile(const char* path, long) {
  native_calls++;
  last_native_path = path;
  return 123;
}
gz::u32 DeleteFile(const char* path) {
  native_calls++;
  last_native_path = path;
  return 123;
}
gz::u32 OpenFile(FileHandle*, const char* path, int) {
  native_calls++;
  last_native_path = path;
  return 123;
}
void CloseFile(FileHandle) { native_calls++; }
gz::u32 GetFileSize(long*, FileHandle) {
  native_calls++;
  return 123;
}
gz::u32 ReadFile(unsigned long*, FileHandle, long, void*, unsigned long) {
  native_calls++;
  return 123;
}
gz::u32 WriteFile(FileHandle, long, const void*, unsigned long, const WriteOption&) {
  native_calls++;
  return 123;
}
}  // namespace nn::fs

namespace {

constexpr std::string_view kSettings = "ootgz:/sloperinaGZ/settings.ini";

void test_native_mounts() {
  native_mount = 0;
  SdFs fs;
  assert(fs.mount() && fs.is_mounted());
  assert(normal_mounts == 1 && debug_mounts == 0 && service_lookups == 0 && calls == 0);
  assert(fs.init_directory_api() && fs.can_delete_tree());
  auto d = fs.open_dir(kSdDir, OpenDirMode::All);
  assert(d.has_value() && last_native_path == kSdDir);
  DirEntry entry;
  auto n = fs.read_dir(*d, std::span(&entry, 1));
  assert(n.has_value() && *n == 1 && entry.type == DirEntryType::Directory);
  fs.close_dir(*d);
  auto tree = fs.delete_tree("ootgz:/sloperinaGZ/save-archives/a");
  assert(!tree.has_value() && tree.error() == FsError::IoError && fs.last_result() == 123);
  u8 buf[4];
  auto got = fs.read_at(FsFileHandle{reinterpret_cast<void*>(3)}, 0, buf);
  assert(!got.has_value() && fs.last_result() == 123);
  fs.close_file(FsFileHandle{reinterpret_cast<void*>(3)});
  assert(native_calls == 6 && calls == 0);
  // The old "sd:" prefix is the private mount; a bare game mount root gets its slash.
  native_calls = 0;
  assert(!fs.create_file("sd:/sloperinaGZ/x", 0).has_value() && last_native_path == "ootgz:/sloperinaGZ/x");
  assert(!fs.open_file("save:", OpenMode::Read).has_value() && last_native_path == "save:/");
  assert(native_calls == 2 && calls == 0);
  native_calls = 0;

  native_mount = 7, debug_mount = 0;
  SdFs debug;
  assert(debug.mount() && normal_mounts == 2 && debug_mounts == 1 && service_lookups == 0 && calls == 0);
  assert(!debug.create_file(kSettings, 0).has_value() && native_calls == 1 && calls == 0);
  native_calls = 0;
  std::puts("PASS: native mount, debug mount, no service lookups; paths go to the SDK");
}

void test_kaihen_mount() {
  debug_mount = 7, have_sdk = false;
  SdFs no_sdk;
  assert(!no_sdk.mount() && !no_sdk.is_mounted() && service_lookups == 0 && calls == 0);
  // An SD path on an unmounted filesystem is refused without a call.
  assert(no_sdk.create_file(kSettings, 0).error() == FsError::NotMounted && calls == 0);
  // A failed mount is not tried again.
  const unsigned mounts_before = normal_mounts;
  assert(!no_sdk.mount() && normal_mounts == mounts_before);

  have_sdk = true, have_service = false;
  SdFs no_service;
  assert(!no_service.mount() && service_lookups == 1 && calls == 0);

  have_service = true, fail_command = 65004;
  SdFs failing;
  assert(!failing.mount() && closes == 1);  // ldr:ro closed; nothing else was opened
  fail_command = UINT32_MAX;

  SdFs fs;
  assert(fs.mount() && fs.is_mounted() && closes == 4);  // ldr:ro, homebrew and FS root closed; SD kept
  assert(fs.can_delete_tree());
  unsigned before = calls;
  assert(fs.mount() && calls == before);  // mounted: no calls

  // Outside the tool's folders, or not a plain path: refused, with no call of either kind.
  for (const std::string_view bad :
       {"ootgz:/other", "ootgz:/sloperinaGZ/../save", "ootgz:/sloperinaGZ/./x", "ootgz:/sloperinaGZ//x",
        "ootgz:/sloperinaGZ/x:y", "ootgz:/sloperinaGZ\\x", "ootgz:/sloperinaGZevil/x"}) {
    auto r = fs.delete_file(bad);
    assert(!r.has_value() && r.error() == FsError::InvalidPath);
  }
  assert(calls == before && native_calls == 0);
  // Game mounts still go to the SDK while the session is up.
  assert(!fs.delete_file("save:/slot_00/test").has_value() && native_calls == 1);
  assert(!fs.open_file("content:/asset", OpenMode::Read).has_value() && native_calls == 2 && calls == before);
  native_calls = 0;

  assert(fs.create_dir("ootgz:/ootgz/lang").has_value() && last_ipc_path == "/ootgz/lang");
  assert(fs.create_dir("sd:/sloperinaGZ/memfiles").has_value() && last_ipc_path == "/sloperinaGZ/memfiles");

  static constexpr char kPayload[] = "input_display=1";
  const auto payload = std::span(reinterpret_cast<const u8*>(kPayload), sizeof(kPayload));
  assert(fs.create_file(kSettings, sizeof(kPayload)).has_value() && exists);
  auto again = fs.create_file(kSettings, sizeof(kPayload));
  assert(!again.has_value() && again.error() == FsError::IoError && fs.last_result() == 88 && exists);
  auto writer = fs.open_file(kSettings, OpenMode::Write);
  assert(writer.has_value());
  assert(fs.write_at(*writer, 0, payload, true).has_value() && last_write_option == 1);
  fs.close_file(*writer);

  auto f = fs.open_file(kSettings, OpenMode::Read);
  assert(f.has_value());
  auto size = fs.file_size(*f);
  assert(size.has_value() && *size == static_cast<i64>(sizeof(kPayload)));
  u8 back[sizeof(kPayload)];
  auto got = fs.read_at(*f, 0, back);
  assert(got.has_value() && *got == sizeof(back) && std::memcmp(back, kPayload, sizeof(back)) == 0);
  const FsFileHandle stale = *f;
  fs.close_file(*f);
  assert(!fs.file_size(stale).has_value() && fs.last_result() == kSdIpcBad);
  f = fs.open_file(kSettings, OpenMode::Read);
  assert(f.has_value() && f->raw != stale.raw);  // the same slot again, a new handle
  assert(!fs.file_size(stale).has_value() && fs.last_result() == kSdIpcBad);
  fs.close_file(*f);

  auto d = fs.open_dir(kSdDir, OpenDirMode::All);
  assert(d.has_value());
  DirEntry entry;
  auto n = fs.read_dir(*d, std::span(&entry, 1));
  assert(n.has_value() && *n == 1 && entry.name_view() == "settings.ini" && entry.size == 12);
  assert(!fs.file_size(FsFileHandle{d->raw}).has_value() && fs.last_result() == kSdIpcBad);  // not a file
  fs.close_dir(*d);

  // 64 handles at once; the 65th open fails and closes the handle it got.
  FsFileHandle all[SdFs::kMaxPrivateHandles];
  for (auto& h : all) {
    auto opened = fs.open_file("ootgz:/sloperinaGZ/x", OpenMode::Read);
    assert(opened.has_value());
    h = *opened;
  }
  before = closes;
  auto full = fs.open_file("ootgz:/sloperinaGZ/x", OpenMode::Read);
  assert(!full.has_value() && full.error() == FsError::NotFound && closes == before + 1);
  for (auto h : all)
    fs.close_file(h);
  assert(closes == before + 1 + SdFs::kMaxPrivateHandles);

  fail_command = 1;  // a delete that fails: the error comes through
  auto del = fs.delete_file(kSettings);
  assert(!del.has_value() && del.error() == FsError::NotFound && fs.last_result() == 99 && exists);
  fail_command = UINT32_MAX;
  assert(fs.delete_file(kSettings).has_value() && !exists);
  assert(fs.delete_tree("ootgz:/sloperinaGZ/save-archives/a").has_value() &&
         last_ipc_path == "/sloperinaGZ/save-archives/a");

  // write_file replaces the file: delete, create at the new size, write with flush.
  std::memset(contents, 0, sizeof(contents));
  last_write_option = 0xFFFFFFFFu;
  assert(fs.write_file(kSettings, payload).has_value() && exists && file_size_value == sizeof(kPayload));
  assert(last_write_option == 1 && std::memcmp(contents, kPayload, sizeof(kPayload)) == 0);
  u8 whole[64];
  auto read = fs.read_file(kSettings, whole);
  assert(read.has_value() && *read == sizeof(kPayload) && std::memcmp(whole, kPayload, sizeof(kPayload)) == 0);
  u8 tiny[4];
  assert(fs.read_file(kSettings, tiny).error() == FsError::BufferTooSmall);
  assert(native_calls == 0);
  std::puts("PASS: kaiHEN mount and refusals, SD routing and persistence, directory ABI, stale handles and exhaustion");
}

}  // namespace

int main() {
  test::fake_got().module_of = module_of;
  test::fake_got().export_symbol = export_symbol;
  test_native_mounts();
  test_kaihen_mount();
  std::printf("test_fs_adapter: all checks passed\n");
  return 0;
}
