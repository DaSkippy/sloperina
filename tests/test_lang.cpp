#include <cassert>
#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

#include "app/feature.hpp"
#include "app/lang.hpp"
#include "app/ui/builder.hpp"
#include "app/ui/menu.hpp"
#include "fakes/fake_fs.hpp"
#include "render/ui_frame.hpp"

using namespace gz;
using namespace gz::app;

namespace {

constexpr std::string_view kLangDir = "ootgz:/sloperinaGZ/lang/";
constexpr std::string_view kOldLangDir = "ootgz:/ootgz/lang/";

void put(test::FakeFileSystem& fs, std::string_view path, std::string_view text) {
  assert(fs.write_file(path, {reinterpret_cast<const u8*>(text.data()), text.size()}).has_value());
}

std::string read_file(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    std::fprintf(stderr, "can't read %s\n", path.c_str());
    assert(false);
  }
  std::ostringstream s;
  s << in.rdbuf();
  return s.str();
}

// A file next to this one's folder in the tree (tests/..): the tests run from the tree's root.
std::string tree_file(std::string_view rel) {
  std::string here = __FILE__;
  const usize slash = here.rfind('/');
  here = slash == std::string::npos ? std::string(".") : here.substr(0, slash);
  return here + "/../" + std::string(rel);
}

// A template's "strings": the keys as written in the file (escapes kept) and decoded. The template
// has one "key": "" pair a line.
struct Keys {
  std::vector<std::string> raw;
  std::set<std::string> decoded;
};

std::string decode_json(std::string_view s) {
  std::string out;
  for (usize i = 0; i < s.size(); ++i) {
    if (s[i] != '\\' || i + 1 == s.size()) {
      out.push_back(s[i]);
      continue;
    }
    const char e = s[++i];
    if (e == 'n')
      out.push_back('\n');
    else if (e == 't')
      out.push_back('\t');
    else if (e == 'u') {
      out.push_back('?');  // the templates have no \u escapes
      i += 4;
    } else {
      out.push_back(e);
    }
  }
  return out;
}

Keys template_keys(const std::string& text) {
  Keys k;
  std::istringstream lines(text);
  std::string line;
  bool in_strings = false;
  while (std::getline(lines, line)) {
    if (line.find("\"strings\"") != std::string::npos) {
      in_strings = true;
      continue;
    }
    const usize open = line.find('"');
    const usize sep = line.rfind("\": \"\"");
    if (!in_strings || open == std::string::npos || sep == std::string::npos || sep <= open)
      continue;
    const std::string raw = line.substr(open + 1, sep - open - 1);
    k.raw.push_back(raw);
    k.decoded.insert(decode_json(raw));
  }
  return k;
}

// A complete translation of `keys`: each one as "~" and itself (its conversions kept, so every
// format is taken).
std::string marked_translation(const Keys& keys) {
  std::string out = "{\n  \"language\": \"marked\",\n  \"strings\": {\n";
  for (usize i = 0; i < keys.raw.size(); ++i) {
    out += "    \"" + keys.raw[i] + "\": \"~" + keys.raw[i] + "\"";
    out += i + 1 < keys.raw.size() ? ",\n" : "\n";
  }
  out += "  }\n}\n";
  return out;
}

bool has_words(std::string_view s) {
  for (usize i = 0; i + 1 < s.size(); ++i) {
    if (s[i] >= 'a' && s[i] <= 'z' && s[i + 1] >= 'a' && s[i + 1] <= 'z')
      return true;
  }
  return false;
}

// What the menu shows of one page with the cursor on one row: the breadcrumb, the hint, each row's
// label and each option's chosen value; and the name its notice gives the row when it changes or runs
// (its log label, else its label).
struct Shown {
  std::string where;
  std::vector<std::string> texts;
};

render::TextPanel g_panel;  // big: kept off the stack

std::vector<Shown> walk_menu() {
  std::vector<Shown> all;
  auto& ms = menu_system();
  for (u16 id = 0; ms.page(id); ++id) {
    for (usize i = 0; MenuPage* p = ms.page(id); ++i) {
      ms.set_open(true);
      ms.goto_page(id);  // (a page of files is built again as it's opened)
      if (i >= p->items.size())
        break;
      p->cursor = i;
      ms.render(g_panel, 2);
      const MenuItem& it = p->items[i];
      const bool noticed = std::holds_alternative<ToggleData>(it.data) ||
                           std::holds_alternative<ChoiceData>(it.data) || std::holds_alternative<ActionData>(it.data);
      Shown s{std::string(p->title) + " @" + std::to_string(i), {}};
      s.texts.emplace_back(noticed ? tr(it.log_label.data() != nullptr ? it.log_label : it.label) : "");
      s.texts.emplace_back(g_panel.crumb.data());
      s.texts.emplace_back(g_panel.hint.data());
      for (const auto& rm : g_panel.row_meta) {
        s.texts.emplace_back(rm.label.data());
        s.texts.emplace_back(rm.is_choice ? rm.value.data() : "");
      }
      all.push_back(std::move(s));
    }
  }
  ms.set_open(false);
  return all;
}

void build_feature_menus() {
  auto& ms = menu_system();
  ms.reset();
  MenuBuilder root(ms, ms.root_page());
  for_each_feature([&](Feature& f) { f.on_menu(root); });
  root.back("close");
  ms.finalize_pages();
}

// Each text shown in English that the translated menu shows the same: the texts that fell back.
std::set<std::string> fallbacks(const std::vector<Shown>& en, const std::vector<Shown>& tr) {
  assert(en.size() == tr.size());
  std::set<std::string> out;
  for (usize s = 0; s < en.size(); ++s) {
    assert(en[s].where == tr[s].where && en[s].texts.size() == tr[s].texts.size());
    for (usize t = 0; t < en[s].texts.size(); ++t) {
      const std::string& e = en[s].texts[t];
      if (has_words(e) && e == tr[s].texts[t])
        out.insert(e);
    }
  }
  return out;
}

void test_loading() {
  test::FakeFileSystem fs;
  // Found in the folder, else the old one; a language with no name is its code; one too big or empty
  // isn't found; the menu's list is English and the files found, in the codes' order.
  put(fs, std::string(kLangDir) + "fr.json", R"({"language": "Français", "strings": {"on": "oui"}})");
  put(fs, std::string(kOldLangDir) + "de.json", R"({"strings": {"on": "an"}})");
  put(fs, std::string(kLangDir) + "it.json", "");
  put(fs, std::string(kLangDir) + "nl.json", std::string(LangTable::kMaxFileSize, ' '));
  lang_scan(fs);
  const auto names = lang_names();
  assert(names[0] == "english" && names[2] == "Francais" && names[3] == "de");
  assert(lang_found(0) && lang_found(2) && lang_found(3) && !lang_found(1) && !lang_found(4) && !lang_found(6));
  assert(lang_index_of("fr") == 2 && lang_index_of("it") == 0 && lang_index_of("xx") == 0);
  assert(lang_table().load_from_fs(fs, "de") && tr("on") == "an");
  assert(lang_table().load_from_fs(fs, "fr") && tr("on") == "oui" && tr("off") == "off");
  assert(!lang_table().load_from_fs(fs, "it") && tr("on") == "on");  // unreadable: English
  assert(lang_table().load_from_fs(fs, "en") && tr("on") == "on");

  // A later pair of the same key wins; "" stays English; pairs at any depth; escapes (\n and \t as
  // spaces, \uXXXX and UTF-8 folded to ASCII, '?' outside Latin-1, any other escaped character as
  // itself).
  static LangTable lt;
  char text[] = R"({"language": "x", "strings": {"a": "1", "b": "", "a": "2", "nested": {"c": "3"},
                  "esc": "líne\none\ttwo \"q\" back\\slash \/ caf\u00e9 \u4e2d 中"}})";
  assert(lt.load_json(text));
  assert(lt.translate("a") == "2" && lt.translate("b") == "b" && lt.translate("c") == "3");
  assert(lt.translate("esc") == "line one two \"q\" back\\slash / cafe ? ?");
  assert(lt.language_name() == "x" && lt.translate("language") == "language");
  // A format is taken only with the English one's conversions, in order.
  char fmt[] = R"({"%d of %d": "%d de %d", "%s: %d": "%d: %s", "%.2f m": "%.1f m", "%5s|%-3d": "%s|%d"})";
  assert(lt.load_json(fmt));
  assert(lt.translate_fmt("%d of %d") == "%d de %d" && lt.translate_fmt("%s: %d") == "%s: %d");
  assert(lt.translate_fmt("%.2f m") == "%.1f m" && lt.translate_fmt("%5s|%-3d") == "%s|%d");
}

// A translation written for 0.0.18 (every string of its template) translates the menu as it did: no
// label, hint, breadcrumb or option the menu shows from its strings is left in English.
void test_0_0_18_translation() {
  const Keys old_keys = template_keys(read_file(tree_file("tests/data/lang-0.0.18-template.json")));
  const Keys new_keys = template_keys(read_file(tree_file("lang/template.json")));
  assert(old_keys.raw.size() == 1876 && old_keys.decoded.size() == 1876);

  test::FakeFileSystem fs;
  put(fs, std::string(kLangDir) + "es.json", marked_translation(old_keys));
  put(fs, std::string(kLangDir) + "custom.json", marked_translation(new_keys));
  lang_scan(fs);
  // "language" is also one of the strings (the settings row): its translation, the last "language"
  // in the file, names the language, and the row stays English, as in 0.0.18.
  assert(lang_names()[1] == "~language" && lang_found(1));

  build_feature_menus();
  lang_table().clear();
  const auto english = walk_menu();
  assert(lang_table().load_from_fs(fs, "es"));
  assert(lang_table().count() == old_keys.decoded.size() - 1);
  const auto old_shown = walk_menu();
  assert(lang_table().load_from_fs(fs, "custom"));
  const auto new_shown = walk_menu();
  lang_table().clear();

  // The 0.0.18 file: what's left in English is never one of its strings; it's a text 0.0.18 didn't
  // have (in this tree's template) or a text made at run time (a name, a number), as with 0.0.18.
  // A string of 0.0.18's that it showed in English too: the time of day's line, made when it's drawn.
  const std::set<std::string> english_in_0_0_18 = {"no clock now"};
  // Texts 0.0.18 showed in English, its template lacking them: added after the template was last
  // written (the cucco tests, mute bgm), hints split over two lines in its source, texts with a path or
  // the game's name for something in them.
  const std::set<std::string> new_texts = {
      "L, then L again: archive the save as it is, then put this one in its place (options kept); then "
      "load it from the game's Load screen",
      "L: sd:/sloperinaGZ/markers.txt, after editing it by hand (its lines: shown, x, y, z, map, name)",
      "Link holding a cucco: (to the well's ledge first, if ticked below) sets it down and catches it as "
      "it falls in, so it drowns in his hands (L again: stop)",
      "Link swimming at the surface: drops him 1 to 192 up, twice each, and logs how deep he goes (L "
      "again: stop)",
      "Try to Drown",
      "cucco test, move Link to the ledge:",
      "cucco test: Try to Drown",
      "cucco tests",
      "each hard save becomes the next \"#008 - <location> - <date>\" where new archives go (as archive "
      "now); off: dated, with the autosaves",
      "health, magic, rupees, equipment, bottles to flaglog/PlayerStatusChanges.csv",
      "join it to the watches box, just above or below it at the same width: the two go where the "
      "watches go (while the watches show)",
      "misc.",
      "move Link to the ledge",
      "mute bgm",
      "on: the test takes him to Kakariko's well's ledge, facing the water, first; off: it starts where "
      "he stands (put him at the edge facing the water)",
      "quest stages the game changes, and why, to flaglog/StoryEvents.csv",
      "the Npc_Equipment_ actors, kept out of all characters below",
  };
  usize translated = 0;  // (the walk saw the menu: most of what it shows is translated)
  for (usize i = 0; i < english.size(); ++i)
    for (usize t = 0; t < english[i].texts.size(); ++t)
      translated += english[i].texts[t] != old_shown[i].texts[t] ? 1 : 0;
  assert(english.size() > 1000 && translated > 3000);
  usize failures = 0;
  for (const auto& e : fallbacks(english, old_shown)) {
    if (old_keys.decoded.contains(e) ? !english_in_0_0_18.contains(e)
                                     : new_keys.decoded.contains(e) && !new_texts.contains(e)) {
      std::printf("FAIL shown in English with a 0.0.18 translation: \"%s\"\n", e.c_str());
      ++failures;
    }
  }
  // This tree's template: every text the menu shows from it is translated. (What's left in English is
  // made at run time: the game's names, a filter's "name has: ...".)
  for (const auto& e : fallbacks(english, new_shown)) {
    if (new_keys.decoded.contains(e)) {
      std::printf("FAIL template string shown in English: \"%s\"\n", e.c_str());
      ++failures;
    }
  }
  std::fflush(stdout);
  assert(failures == 0);
}

}  // namespace

int main() {
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  test_loading();
  test_0_0_18_translation();
  std::puts("test_lang: ok");
  return 0;
}
