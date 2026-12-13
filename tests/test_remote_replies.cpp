// The remote control's reply to every verb, with no game running: each verb with no arguments, with a
// bad one and (for the menu's verbs) on a real menu, against tests/golden/remote_replies.txt.
// GZ_GOLDEN_WRITE=1 writes the golden file from this build instead of comparing, and the suite then fails.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "app/feature.hpp"
#include "app/remote.hpp"
#include "app/remote_args.hpp"
#include "app/remote_debug.hpp"
#include "app/remote_menu.hpp"
#include "app/ui/builder.hpp"
#include "app/ui/menu.hpp"

using namespace gz;
using namespace gz::app;

namespace {

bool g_magic = false;
i32 g_speed = 1, g_rupees = 10;
constexpr std::array<std::string_view, 3> kSpeeds = {"slow", "normal", "fast"};

void build_menu() {
  auto& ms = menu_system();
  ms.reset();
  MenuBuilder root(ms, ms.root_page());
  root.submenu("cheats", [](MenuBuilder& c) {
    c.toggle("infinite magic", g_magic)
        .choice("speed", g_speed, kSpeeds)
        .int_range("rupees", g_rupees, 0, 999)
        .action("reload map", []() noexcept {});
  });
  root.heading("notes").label("Practice ROM");
  root.back("close");
  ms.finalize_pages();
}

std::string g_got;

void reply(std::string_view line) {
  std::array<char, 4096> buf{};
  StringSink out(buf);
  const bool ok = remote_controller().dispatch_line(line, out);
  std::string text(out.view());
  for (char& c : text)
    if (c == '\n')
      c = '|';
  g_got += std::string(line) + " => " + (ok ? "ok: " : "err: ") + text + "\n";
}

void check_golden(const std::string& got) {
  const char* path = "tests/golden/remote_replies.txt";
  if (const char* w = std::getenv("GZ_GOLDEN_WRITE"); w && w[0] == '1') {
    std::ofstream(path) << got;
    std::printf("test_remote_replies: GZ_GOLDEN_WRITE is set: wrote %s, compared nothing; failing\n", path);
    std::exit(1);
  }
  std::ifstream in(path);
  assert(in && "tests/golden/remote_replies.txt missing (run from the repository's top)");
  std::stringstream want;
  want << in.rdbuf();
  if (want.str() == got)
    return;
  std::istringstream a(want.str()), b(got);
  std::string la, lb;
  for (int n = 1;; ++n) {
    const bool ha = static_cast<bool>(std::getline(a, la)), hb = static_cast<bool>(std::getline(b, lb));
    if (!ha && !hb)
      break;
    if (!ha || !hb || la != lb) {
      std::fprintf(stderr, "%s:%d:\n  want %s\n  got  %s\n", path, n, ha ? la.c_str() : "(end)",
                   hb ? lb.c_str() : "(end)");
      break;
    }
  }
  assert(false && "remote replies differ from the golden file");
}

}  // namespace

int main() {
  build_menu();
  std::vector<std::string> verbs = {"onerr", "status", "wait",  "pause", "step", "run",   "talk",
                                    "choose", "trace", "input", "fire",  "echo", "pausetype", "texdump",
                                    "event", "flag",   "str",   "actors"};
  for (const auto& list : {remote::menu_verbs(), remote::debug_verbs()})
    for (const RemoteVerb& v : list)
      verbs.emplace_back(v.name);
  for (Feature* f : feature_registry())
    if (f)
      for (const FeatureVerb& v : f->remote_verbs())
        verbs.emplace_back(v.name);
  // The verbs that start something in the game or wait on it are given only lines they refuse.
  for (const auto& v : verbs) {
    if (v == "pause" || v == "step" || v == "run" || v == "fire" || v == "input") {
      reply(v + " zz 1 2");
      continue;
    }
    reply(v);
    reply(v + " zz 1 2");
  }
  // The menu's verbs on a real menu.
  for (const char* line : {"menu", "menu cheats", "get cheats/rupees", "set cheats/rupees = 250",
                           "get cheats/rupees", "set cheats/speed = fast", "get cheats/speed",
                           "set cheats/infinite magic = on", "get cheats/infinite magic", "get cheats/nothing",
                           "press cheats/reload map", "echo hello  there", "nonsense 1"})
    reply(line);
  check_golden(g_got);
  std::printf("test_remote_replies: all checks passed (%zu verbs)\n", verbs.size());
  return 0;
}
