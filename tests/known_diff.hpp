#pragma once

#include <cstdio>
#include <cstdlib>

// KNOWN_DIFF(cond, what): an expectation the code does not meet today, kept so the difference stays
// visible. While `cond` is false the suite prints one "KNOWN DIFFERENCE" line and goes on; once it holds,
// the suite stops, so the check is turned into an assert. GZ_KNOWN_DIFF_FATAL=1 in the environment makes
// the known differences fail as well.
#define KNOWN_DIFF(cond, what) ::gz::test::known_diff(static_cast<bool>(cond), #cond, what, __FILE__, __LINE__)

namespace gz::test {

inline void known_diff(bool holds, const char* expr, const char* what, const char* file, int line) {
  if (holds) {
    std::fprintf(stderr, "%s:%d: known difference no longer seen, make it an assert: %s (%s)\n", file, line,
                 what, expr);
    std::abort();
  }
  std::printf("KNOWN DIFFERENCE %s:%d: %s\n", file, line, what);
  if (const char* fatal = std::getenv("GZ_KNOWN_DIFF_FATAL"); fatal && fatal[0] == '1')
    std::abort();
}

}  // namespace gz::test
