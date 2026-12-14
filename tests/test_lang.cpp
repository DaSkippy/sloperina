#include <cassert>
#include <cstdio>
#include <string>
#include <string_view>

#include "app/lang.hpp"
#include "fakes/fake_fs.hpp"

using namespace gz;
using namespace gz::app;

namespace {

constexpr std::string_view kLangDir = "ootgz:/sloperinaGZ/lang/";
constexpr std::string_view kOldLangDir = "ootgz:/ootgz/lang/";

void put(test::FakeFileSystem& fs, std::string_view path, std::string_view text) {
  assert(fs.write_file(path, {reinterpret_cast<const u8*>(text.data()), text.size()}).has_value());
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

}  // namespace

int main() {
  test_loading();
  std::puts("test_lang: ok");
  return 0;
}
