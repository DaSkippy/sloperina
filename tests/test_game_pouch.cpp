// Host tests for the upgrade tables' item lists: every pouch item an upgrade uses (once each, in
// level order) and which items each level holds.
#include <array>
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <string_view>

#include "game/pouch.hpp"

using namespace gz;
using namespace gz::game;

namespace {

using Items = std::array<std::string_view, 8>;

void expect_items(UpgradeKind kind, std::initializer_list<std::string_view> want) {
  Items out{};
  out.fill("unset");
  const usize n = upgrade_pouch_items(kind, out);
  assert(n == want.size());
  usize i = 0;
  for (const std::string_view w : want)
    assert(out[i++] == w);
  for (; i < out.size(); ++i)
    assert(out[i] == "unset");  // the rest is left as it was
}

void test_pouch_items() {
  expect_items(UpgradeKind::Stick,
               {"Item_StickBag_Small", "Item_StickBag_Medium", "Item_StickBag_Large"});
  expect_items(UpgradeKind::Wallet, {"Item_Wallet_Small", "Item_Wallet_Medium", "Item_Wallet_Large"});
  // Level 2 repeats level 1's item: listed once.
  expect_items(UpgradeKind::Magic, {"Item_FairyBless_MP", "Item_FairyBless_MPDouble"});
  expect_items(UpgradeKind::Defense, {"Item_FairyBless_DefenseDouble"});
  expect_items(UpgradeKind::Bracelet, {"Armor_Child_Gauntlet_Goron"});
  expect_items(UpgradeKind::Gauntlets, {"Armor_Adult_Gauntlet_Silver", "Armor_Adult_Gauntlet_Gold"});
  expect_items(UpgradeKind::Scale, {"Item_Scale_Silver", "Item_Scale_Gold"});
  // Out of range: nothing.
  Items out{};
  assert(upgrade_pouch_items(UpgradeKind::Count, out) == 0);
  assert(upgrade_pouch_items(static_cast<UpgradeKind>(200), out) == 0);
}

void test_level_has() {
  assert(upgrade_level_has(UpgradeKind::Magic, 1, "Item_FairyBless_MP"));
  assert(!upgrade_level_has(UpgradeKind::Magic, 1, "Item_FairyBless_MPDouble"));
  assert(upgrade_level_has(UpgradeKind::Magic, 2, "Item_FairyBless_MP"));
  assert(upgrade_level_has(UpgradeKind::Magic, 2, "Item_FairyBless_MPDouble"));
  // Level 3 is past the magic meter's levels; level 0 holds nothing.
  assert(!upgrade_level_has(UpgradeKind::Magic, 3, "Item_FairyBless_MP"));
  assert(!upgrade_level_has(UpgradeKind::Magic, 0, "Item_FairyBless_MP"));
  // An empty name never matches, not even an empty slot.
  assert(!upgrade_level_has(UpgradeKind::Magic, 1, ""));
  assert(!upgrade_level_has(UpgradeKind::Magic, 0, ""));
  assert(!upgrade_level_has(UpgradeKind::Stick, 2, "Item_StickBag_Small"));
  assert(upgrade_level_has(UpgradeKind::Stick, 3, "Item_StickBag_Large"));
  assert(!upgrade_level_has(UpgradeKind::Count, 1, "Item_StickBag_Small"));

  // Every level of every upgrade against every item of the table.
  usize matches = 0;
  for (usize k = 0; k < kUpgrades.size(); ++k) {
    for (usize level = 0; level < 5; ++level) {
      for (const auto& def : kUpgrades)
        for (const auto& pair : def.items)
          for (const std::string_view item : pair)
            matches += upgrade_level_has(static_cast<UpgradeKind>(k), level, item) ? 1u : 0u;
    }
  }
  assert(matches == 29);
}

}  // namespace

int main() {
  test_pouch_items();
  test_level_has();
  std::printf("test_game_pouch: all checks passed\n");
  return 0;
}
