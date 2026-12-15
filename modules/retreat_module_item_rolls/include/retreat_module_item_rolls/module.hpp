// Item rolls (crawler plan, phase 2): makes grid item instances from the game's GridItemCatalog: a base, a rarity tier
// picked by weight, as many random affixes from the base's pool as the rarity allows, values lifted by the item level,
// and a level requirement. Rolls draw from SimulationRng (deterministic under a script, the same bits on native and
// web). Every instance gets a new unique uid from the contract's saved counter.
//
// New items go into the character's bag (the contract container `bag/<character>`, owned by the bag module) in one
// atomic save; when they do not all fit, nothing is given and the player is told. Without a bag nothing can be given.
//
// Commands (player requests, routed to the server like every crawler request):
//   items.grant <base> <rarity> <item level>   a chosen item
//   items.grant_test <count>                   random items at random item levels up to test_max_item_level
//   items.grant_gold <amount>
// They are test tools until dungeons and loot exist: clients may send them only when ItemRollsConfig::test_commands is
// on, which also shows a "Test items" panel with buttons while playing.
//
// Numbers and the level-requirement rule (requirement = item level) are placeholders.
#pragma once

#include <cstdint>
#include <string>

#include "retreat_engine_api/app.hpp"

namespace retreat::modules_item_rolls {

// Placeholder numbers and switches of item rolls (insert before installing the module to change).
struct ItemRollsConfig {
    // Test commands from clients and the test panel (off by default; a testbed turns it on).
    bool test_commands = false;
    // The highest item level items.grant_test rolls (each item 1 to this).
    std::uint32_t test_max_item_level = 10;
    // The base items.grant_gold gives.
    std::string gold_base = "gold";

    [[nodiscard]] bool operator==(const ItemRollsConfig&) const = default;
};

// The id of the test panel.
inline constexpr const char* test_panel_id = "item_rolls_test";

// Adds item rolls and the `items.*` commands.
void install_item_rolls(engine_api::App& app);

}  // namespace retreat::modules_item_rolls
