#pragma once

#include <span>
#include <string_view>

namespace gz::test {

// What the host platform::log_line stub answers: lines[i] for line i (0 = newest), empty past the end.
// Empty by default: the host log holds nothing.
struct FakeLog {
  std::span<const std::string_view> lines{};
};

FakeLog& fake_log() noexcept;

}  // namespace gz::test
