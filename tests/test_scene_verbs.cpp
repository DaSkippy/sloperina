// Host test for the scene verbs' replies with no game: quest's index and stage checks at the edges
// of the quest table, and warp's status, its refusal of a map the warp list doesn't have, and a listed map
// that can't start with no game.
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
  const bool ok = quests_feature().remote_quest(args, out);
  assert(ok || out.view().starts_with("err: "));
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
  assert(quest(line(0, "Step1")) == "err: quest failed\n");
  assert(quest(line(n - 1, "Step1")) == "err: quest failed\n");
  {  // which the verb returns as its failure
    std::array<char, 64> buf{};
    StringSink out(buf);
    assert(!quests_feature().remote_quest(line(0, "Step1"), out));
  }
  // past its end
  assert(quest(line(n, "Step1")) == "err: bad quest index or stage\n");
  assert(quest(line(n + 1, "Step1")) == "err: bad quest index or stage\n");
  assert(quest("18446744073709551615 Step1") == "err: bad quest index or stage\n");
  assert(quest("18446744073709551616 Step1") == "err: bad quest index or stage\n");
  assert(quest("tutorials") == "tutorials marked seen\n");

  std::array<char, 128> buf{};
  StringSink out(buf);
  assert(warp_feature().remote_warp("status", out) && out.view() == "none\n");
  out.clear();  // a map the warp list doesn't have is refused before anything is started
  assert(!warp_feature().remote_warp("zz 1 2", out) && out.view() == "err: warp: zz isn't a map of the warp list\n");
  out.clear();  // a listed map, with a spawn the list has or not, is passed on; with no game here,
                // neither the event nor the fallback can start, and the reply says so
  assert(!warp_feature().remote_warp("KokiriForest_Child KokiriForest_FrontOfLostWood", out) &&
         out.view() == "err: warp KokiriForest_Child KokiriForest_FrontOfLostWood: not started (game data not found)\n");
  out.clear();
  assert(!warp_feature().remote_warp("KokiriForest_Child zz", out) &&
         out.view() == "err: warp KokiriForest_Child zz: not started (game data not found)\n");
  out.clear();
  assert(warp_feature().remote_warp("status", out) && out.view() == "none\n");
  std::puts("test_scene_verbs: ok");
  return 0;
}
