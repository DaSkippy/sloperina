#pragma once

#include <span>
#include <string_view>

namespace gz::test {

// What the host platform::log_line stub answers: lines[i] for line i (0 = newest), empty past the end.
// Empty by default: the host log holds nothing. `printed`, when set, is given each platform::log_printf
// line, formatted (cut at 255 characters).
struct FakeLog {
  std::span<const std::string_view> lines{};
  void (*printed)(std::string_view line) noexcept = nullptr;
};

FakeLog& fake_log() noexcept;

}  // namespace gz::test
