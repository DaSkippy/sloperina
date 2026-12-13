// Host tests for lank_swap_names: the AnimationParam string-table patch on built tables.
#include <cassert>
#include <cstdio>
#include <string>
#include <string_view>

#include "features/link/lank.hpp"

using namespace gz;
using namespace gz::features;

namespace {

constexpr std::string_view kSets[] = {"Demo_Animation", "01_Animation", "02_Animation",
                                      "03_Animation",   "04_Animation", "Cba_Animation"};

// NUL-terminated strings, one after the other.
std::string table(std::initializer_list<std::string_view> strings) {
  std::string out;
  for (const std::string_view s : strings) {
    out.append(s);
    out.push_back('\0');
  }
  return out;
}

i32 swap(std::string& t, int age, bool on) {
  return lank_swap_names({reinterpret_cast<u8*>(t.data()), t.size()}, age, on);
}

usize count(const std::string& t, std::string_view s) {
  usize n = 0;
  for (usize at = t.find(s); at != std::string::npos; at = t.find(s, at + 1))
    ++n;
  return n;
}

// The key, then the six shared sets with the prefixes given (C child, A adult), then `extra`.
std::string shared_table(std::string_view prefixes, std::initializer_list<std::string_view> extra = {}) {
  std::string t = table({"Root", "ModelProjectName"});
  for (usize i = 0; i < 6; ++i) {
    t.append(prefixes[i] == 'C' ? "Player_Child_" : "Player_Adult_");
    t.append(kSets[i]);
    t.push_back('\0');
  }
  t.append(table(extra));
  return t;
}

void test_child_table() {
  std::string t = shared_table("CCCCCC", {"Other"});
  assert(swap(t, kLankChild, true) == 6);
  assert(count(t, "Player_Adult_") == 6 && count(t, "Player_Child_") == 0);
  assert(swap(t, kLankChild, true) == 0);
  assert(swap(t, kLankChild, false) == 6);
  assert(t == shared_table("CCCCCC", {"Other"}));
  assert(swap(t, kLankAdult, true) == -1);  // no adult-only set: this is the child's table
  assert(t == shared_table("CCCCCC", {"Other"}));
  std::puts("PASS: child table swaps both ways, refuses the adult's age");
}

void test_adult_table() {
  for (const std::string_view adult_only : {"Player_Dark_Animation", "Player_Adult_02_H_Animation"}) {
    std::string t = shared_table("AAAAAA", {adult_only});
    assert(swap(t, kLankAdult, true) == 6);
    assert(count(t, "Player_Child_") == 6);
    assert(swap(t, kLankAdult, false) == 6);
    assert(t == shared_table("AAAAAA", {adult_only}));
    assert(swap(t, kLankChild, true) == -1);
  }
  // the adult-only set may come before the shared ones
  std::string t = table({"ModelProjectName", "Player_Dark_Animation"});
  t.append(shared_table("AAAAAA").substr(table({"Root", "ModelProjectName"}).size()));
  assert(swap(t, kLankAdult, true) == 6);
  std::puts("PASS: adult table swaps both ways, refuses the child's age");
}

void test_mixed_and_counts() {
  std::string t = shared_table("CACACA");
  assert(swap(t, kLankChild, true) == 3);
  assert(count(t, "Player_Adult_") == 6);
  assert(swap(t, kLankChild, false) == 6);

  std::string five = table({"ModelProjectName"});
  for (usize i = 0; i < 5; ++i)
    five.append(table({std::string("Player_Child_").append(kSets[i])}));
  const std::string five_copy = five;
  assert(swap(five, kLankChild, true) == -1);
  assert(five == five_copy);

  std::string seven = shared_table("CCCCCC", {"Player_Child_Demo_Animation"});
  assert(swap(seven, kLankChild, true) == -1);

  std::string twelve = shared_table("CCCCCC");
  twelve.append(shared_table("CCCCCC").substr(table({"Root", "ModelProjectName"}).size()));
  assert(swap(twelve, kLankChild, true) == -1);
  std::string thirteen = twelve + table({"Player_Child_Cba_Animation"});
  const std::string thirteen_copy = thirteen;
  assert(swap(thirteen, kLankChild, true) == -1);
  assert(thirteen == thirteen_copy);
  std::puts("PASS: mixed prefixes; five, seven, twelve and thirteen names refused unchanged");
}

void test_where_names_count() {
  // no key, an empty span, a key without its NUL
  std::string no_key = table({"Player_Child_Demo_Animation"});
  assert(swap(no_key, kLankChild, true) == -1);
  std::string empty;
  assert(swap(empty, kLankChild, true) == -1);
  std::string key_only = "ModelProjectName";
  assert(swap(key_only, kLankChild, true) == -1);
  std::string key_last = table({"ModelProjectName"});
  assert(swap(key_last, kLankChild, true) == -1);

  // names before the key don't count
  std::string before = table({"Player_Child_Demo_Animation"}) + shared_table("CCCCCC");
  assert(swap(before, kLankChild, true) == 6);
  assert(count(before, "Player_Child_Demo_Animation") == 1);

  // a name not right after a NUL, or with something after its set's name, doesn't count
  std::string inside = shared_table("CCCCCC", {"XPlayer_Child_Demo_Animation", "Player_Child_Demo_AnimationX"});
  assert(swap(inside, kLankChild, true) == 6);
  assert(count(inside, "XPlayer_Child_Demo_Animation") == 1 && count(inside, "Player_Child_Demo_AnimationX") == 1);

  // the last name without its NUL at the end of the data doesn't count
  std::string cut = shared_table("CCCCCC");
  cut.pop_back();
  assert(swap(cut, kLankChild, true) == -1);

  // other prefixes are not the shared sets
  std::string other = shared_table("CCCCCC", {"Player_Dark__Demo_Animation", "Player_child_01_Animation"});
  assert(swap(other, kLankChild, true) == 6);
  std::puts("PASS: key, NULs and prefixes decide which names count");
}

}  // namespace

int main() {
  test_child_table();
  test_adult_table();
  test_mixed_and_counts();
  test_where_names_count();
  std::printf("test_link_lank: all checks passed\n");
  return 0;
}
