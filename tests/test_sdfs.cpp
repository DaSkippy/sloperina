#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <span>
#include <string>
#include <string_view>

#include "platform/fs.hpp"

using namespace gz;
using namespace gz::platform;

int main() {
  // Private SD path validation & mount routing ("ootgz:" and legacy "sd:" alias).
  SdWirePath out;
  assert(validate_private_sd_path("ootgz:/sloperinaGZ/settings.ini", out));
  assert(std::strcmp(out.data(), "/sloperinaGZ/settings.ini") == 0);
  assert(validate_private_sd_path("sd:/sloperinaGZ/settings.ini", out));
  assert(std::strcmp(out.data(), "/sloperinaGZ/settings.ini") == 0);
  assert(validate_private_sd_path("ootgz:/ootgz/settings.ini", out));
  assert(std::strcmp(out.data(), "/ootgz/settings.ini") == 0);
  assert(validate_private_sd_path("ootgz:/sloperinaGZ", out));

  // The whole buffer after the path is NUL, whatever it held.
  out.fill('#');
  assert(validate_private_sd_path("sd:/ootgz", out));
  assert(std::string_view(out.data(), 6) == "/ootgz");
  assert(std::ranges::all_of(std::span(out).subspan(6), [](char c) { return c == '\0'; }));

  // The longest path that fits leaves the final NUL; one more is refused and the buffer untouched.
  {
    std::string longest = "ootgz:/sloperinaGZ/" + std::string(0x300 - 13, 'a');
    assert(validate_private_sd_path(longest, out));
    assert(std::strlen(out.data()) == 0x300 && out[0x300] == '\0');
    out.fill('#');
    longest += 'a';
    assert(!validate_private_sd_path(longest, out) && out[0] == '#' && out[0x300] == '#');
  }

  assert(!validate_private_sd_path("ootgz:/atmosphere/config.ini", out));
  assert(!validate_private_sd_path("sd:/atmosphere/config.ini", out));
  assert(!validate_private_sd_path("ootgz:/sloperinaGZ/../secret", out));
  assert(!validate_private_sd_path("ootgz:/sloperinaGZ/.", out));
  assert(!validate_private_sd_path("ootgz:/sloperinaGZ//settings.ini", out));
  assert(!validate_private_sd_path("ootgz:/sloperinaGZ\\settings.ini", out));
  assert(!validate_private_sd_path("content:/Pack/Actor.pack", out));
  assert(!validate_private_sd_path("save:/slot0.sav", out));

  // Game mounts always route to SDK even when kaiHEN session is active.
  assert(route_sd_path("save:/caption.sav", true, out) == PathRoute::Sdk);
  assert(route_sd_path("content:/Pack/Bootup.pack", true, out) == PathRoute::Sdk);
  assert(route_sd_path("ootgz:/sloperinaGZ/log.txt", true, out) == PathRoute::PrivateSd);
  assert(route_sd_path("ootgz:/atmosphere/foo", true, out) == PathRoute::Rejected);
  assert(route_sd_path("ootgz:/sloperinaGZ/log.txt", false, out) == PathRoute::Sdk);

  std::printf("test_sdfs: all checks passed\n");
  return 0;
}
