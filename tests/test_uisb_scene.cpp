// Host test for the scene verbs' replies with no game: quest's index and stage checks at the edges
// of the quest table, and warp's status before any warp.
#include <array>
#include <cassert>
#include <cstdio>
#include <string>
#include <string_view>

#include "core/string.hpp"
#include "features/scene/quests.hpp"
#include "features/scene/warp.hpp"
#include "game/generated/data.h"

using namespace gz;
using namespace gz::features;

namespace {

std::string quest(std::string_view args) {
  std::array<char, 256> buf{};
  StringSink out(buf);
  assert(quests_feature().remote_quest(args, out));
  return std::string(out.view());
}

}  // namespace

int main() {
  const int n = data_n_quests;
  assert(n > 0);
  const auto line = [](long long i, std::string_view stage) {
    FixedString<64> s;
    s.cat(i, ' ', stage);
    return std::string(s.view());
  };
  assert(quest("") == "err: quest <index> <stage>\n");
  assert(quest("3") == "err: quest <index> <stage>\n");
  assert(quest("x Step1") == "err: bad quest index or stage\n");
  assert(quest("-1 Step1") == "err: bad quest index or stage\n");
  assert(quest("0 ") == "err: bad quest index or stage\n");
  assert(quest("0   ") == "err: bad quest index or stage\n");
  // in the table: no game here, so the stage can't be set
  assert(quest(line(0, "Step1")) == "quest failed\n");
  assert(quest(line(n - 1, "Step1")) == "quest failed\n");
  // past its end
  assert(quest(line(n, "Step1")) == "err: bad quest index or stage\n");
  assert(quest(line(n + 1, "Step1")) == "err: bad quest index or stage\n");
  assert(quest("18446744073709551615 Step1") == "err: bad quest index or stage\n");
  assert(quest("18446744073709551616 Step1") == "err: bad quest index or stage\n");
  assert(quest("tutorials") == "tutorials marked seen\n");

  std::array<char, 64> buf{};
  StringSink out(buf);
  assert(warp_feature().remote_warp("status", out) && out.view() == "none\n");
  std::puts("test_uisb_scene: ok");
  return 0;
}
