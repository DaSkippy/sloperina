#include "platform/memory.hpp"

#include <utility>

#include "platform/svc.hpp"

namespace gz::platform {

namespace {

// svcGetInfo's types.
enum class InfoType : u32 {
  HeapRegionAddress = 4,
  HeapRegionSize = 5,
  TotalMemorySize = 6,
  UsedMemorySize = 7,
  AslrRegionAddress = 12,
  AslrRegionSize = 13,
};

std::optional<u64> info(InfoType type) noexcept {
  u64 v = 0;
  if (!svc::get_info(std::to_underlying(type), 0, &v))
    return std::nullopt;
  return v;
}

std::optional<AddrRange> info_range(InfoType addr_type, InfoType size_type) noexcept {
  const auto addr = info(addr_type);
  const auto size = info(size_type);
  if (!addr || !size || *size == 0)
    return std::nullopt;
  return AddrRange{static_cast<uptr>(*addr), static_cast<usize>(*size)};
}

}  // namespace

std::optional<Region> region_at(uptr addr) noexcept {
  svc::MemInfo info{};
  if (svc::query_memory(&info, addr) != 0 || info.size == 0)
    return std::nullopt;
  return Region{static_cast<uptr>(info.addr), static_cast<usize>(info.size), MemPerms(info.perm),
                info.type};
}

bool is_executable(uptr addr) noexcept {
  const auto r = region_at(addr);
  return r && r->perm.has(MemPerm::Exec);
}

void for_each_region(uptr from, uptr to, MemPerms need, FnRef<bool(const Region&)> fn) noexcept {
  for (uptr addr = from; addr < to;) {
    const auto r = region_at(addr);
    if (!r || r->end() <= addr)
      return;
    if (r->perm.has(need) && !fn(*r))
      return;
    addr = r->end();
  }
}

std::optional<AddrRange> heap_region() noexcept {
  return info_range(InfoType::HeapRegionAddress, InfoType::HeapRegionSize);
}

std::optional<AddrRange> aslr_region() noexcept {
  return info_range(InfoType::AslrRegionAddress, InfoType::AslrRegionSize);
}

std::optional<u64> total_memory() noexcept { return info(InfoType::TotalMemorySize); }

std::optional<u64> used_memory() noexcept { return info(InfoType::UsedMemorySize); }

}  // namespace gz::platform
