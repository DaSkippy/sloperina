// Host tests for AgeFeature::map_has_version: which maps have a version for the other age, against
// the warp list.
#include <cassert>
#include <cstdio>
#include <string>
#include <string_view>

#include "features/link/age.hpp"
#include "game/generated/data.h"

using namespace gz;
using namespace gz::features;

namespace {

bool listed(std::string_view name) {
  for (const warp_map_t& wm : game::data::warp_maps()) {
    if (name == std::string_view(wm.name))
      return true;
  }
  return false;
}

// What map_has_version answers, written out: the castle pair always, no child Dinolfos stage, a map
// named for neither age or for this one, and else the other age's name if the warp list has it.
bool expected(std::string_view name, int age) {
  if (name == "HyruleCastle" || name == "GanonCastle")
    return true;
  if (age == kAgeChild && name == "DinolfosStage")
    return false;
  const usize child = name.find("_Child");
  const usize adult = name.find("_Adult");
  const usize suffix = child < adult ? child : adult;
  if (suffix == std::string_view::npos || (age == kAgeChild) == (suffix == child))
    return true;
  std::string other(name.substr(0, suffix));
  other.append(age == kAgeChild ? "_Child" : "_Adult");
  return other.size() < 64 && listed(other);
}

void check(std::string_view name, int age) {
  const bool got = age_feature().map_has_version(name, age);
  if (got != expected(name, age)) {
    std::printf("FAIL: map_has_version(\"%.*s\", %d) = %d\n", static_cast<int>(name.size()), name.data(), age,
                got ? 1 : 0);
    assert(false);
  }
}

void test_listed_maps() {
  usize n = 0, with_other = 0;
  for (const warp_map_t& wm : game::data::warp_maps()) {
    for (const int age : {kAgeNone, kAgeChild, kAgeAdult}) {
      check(wm.name, age);
      with_other += age_feature().map_has_version(wm.name, age) ? 1 : 0;
    }
    ++n;
  }
  assert(n > 50 && with_other > n);
  std::printf("PASS: %zu listed maps at three ages (%zu answers yes)\n", n, with_other);
}

void test_named_cases() {
  assert(age_feature().map_has_version("HyruleCastle", kAgeChild));
  assert(age_feature().map_has_version("GanonCastle", kAgeAdult));
  assert(!age_feature().map_has_version("DinolfosStage", kAgeChild));
  assert(age_feature().map_has_version("DinolfosStage", kAgeAdult));
  assert(age_feature().map_has_version("GoronCity_Child", kAgeChild));
  assert(age_feature().map_has_version("GoronCity_Child", kAgeAdult) == listed("GoronCity_Adult"));
  assert(age_feature().map_has_version("NoSuchMap", kAgeChild));
  assert(age_feature().map_has_version("", kAgeAdult));
  assert(!age_feature().map_has_version("NoSuchMap_Child", kAgeAdult));
  assert(!age_feature().map_has_version("NoSuchMap_Adult", kAgeChild));
  for (const std::string_view name :
       {"GoronCity_Child_Extra", "GoronCity_Adult_Child", "_Child", "_Adult", "X_Chil", "GoronCity_Adul",
        "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA_Child",
        "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA_Adult",
        "DinolfosStage_Child", "HyruleCastle_Child"}) {
    for (const int age : {kAgeNone, kAgeChild, kAgeAdult})
      check(name, age);
  }
  std::puts("PASS: castles, Dinolfos, unlisted and odd names");
}

}  // namespace

int main() {
  test_listed_maps();
  test_named_cases();
  std::printf("test_link_age: all checks passed\n");
  return 0;
}
