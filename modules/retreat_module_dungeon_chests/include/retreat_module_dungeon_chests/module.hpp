// Dungeon chests (crawler plan phase 3; decided with the user: opening chests gives experience, every refill of a chest
// gives experience again to whoever opens it, loot replenishes). Port of the Rust `retreat_module_dungeon_chests`.
//
// Where the game is decided, every chest spot of the map (the contract's ChestSpots) has a contract LootPile
// `loot_chest_<spot>` (looks: a chest), filled from its kind's loot table at its item level
// (DungeonChestsConfig::kinds, game data). The `world_loot` module opens it.
// - Every character that opens it gets the kind's experience once per fill (decided with the user 2026-11-28;
//   LootPileOpened -> XpAwarded); a refill gives it again to everyone.
// - The first opening of a fill starts the refill timer (ChestKind::refill_seconds); when it runs out and nobody has
// the
//   chest open, its contents are replaced by a new roll (what was left goes) and it counts as a new fill.
// - A reset dungeon (the contract's DungeonReset: its gate closed, GDD section 3): every chest in that area fills again
//   at once (a new fill: its experience can be had again), open or not.
//
// Commands (scripts): `chests.refill_now` (every chest waiting for a refill, now), `assert.chest_refills <spot>
// <fills>`.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_gameplay_api/account.hpp"

namespace retreat::modules_dungeon_chests {

// A kind of dungeon chest (game data; the testbed's are placeholders).
struct ChestKind {
    // Stable id, one word (the map's chest spots name it).
    std::string id;
    std::string title;
    std::string loot_table;
    std::uint32_t item_level = 0;
    std::uint32_t xp = 0;
    float refill_seconds = 0.0F;
    [[nodiscard]] bool operator==(const ChestKind&) const = default;
};

// Chest data and placeholder numbers (insert before installing the module to change).
struct DungeonChestsConfig {
    std::vector<ChestKind> kinds;
    // How near a player must stand to open a chest.
    float reach = 1.8F;
    [[nodiscard]] bool operator==(const DungeonChestsConfig&) const = default;
};

// On a chest's pile (authoritative machine only; not replicated).
struct DungeonChest {
    std::string spot;
    std::string kind;
    // Fills so far (the first fill is 1).
    std::uint32_t fills = 0;
    // The characters that got this fill's experience.
    std::vector<gameplay_api::CharacterId> xp_given_to;
    // Ticks until the next fill, counting since the first opening of this fill.
    std::optional<std::uint32_t> refill_in;
    [[nodiscard]] bool operator==(const DungeonChest&) const = default;
};

// The pile name of a chest spot (`chest_<spot>`; the entity is `loot_chest_<spot>`).
[[nodiscard]] std::string chest_pile_name(const std::string& spot);

// Installs the module (the manifest's `plugin`). Insert a DungeonChestsConfig (with kinds) first.
void install_dungeon_chests(engine_api::App& app);

}  // namespace retreat::modules_dungeon_chests
