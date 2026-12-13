#pragma once

// The release this module is, as "<VERSION> (<git describe>)": kBuildVersion from build_version.hpp, which the
// Makefile writes into obj/ and rewrites only when the version changes, so only the units that include this
// header are rebuilt for a new version. Builds without obj/ on their include path (the host tests) get
// "unknown".
#if __has_include("build_version.hpp")
#include "build_version.hpp"
#else
inline constexpr const char kBuildVersion[] = "unknown";
#endif
