#pragma once

#include <string_view>

#include "core/types.hpp"

namespace gz::test {

// What the host platform::got_module_of / got_export stubs answer: each forwards to its function when
// set, and finds nothing (0, nullptr) when not.
struct FakeGot {
  uptr (*module_of)(uptr addr) noexcept = nullptr;
  void* (*export_symbol)(uptr module, std::string_view symbol) noexcept = nullptr;
};

FakeGot& fake_got() noexcept;

}  // namespace gz::test
