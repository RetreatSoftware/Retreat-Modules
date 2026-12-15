// Corpse loot (crawler plan phase 4): death leaves a physical corpse holding everything the character carried and wore;
// it must be looted by hand (the bible).
//
// - On a player's death (the contract's `CombatantDied` of a body playing a saved character, in
//   `gameplay_rewards_set`, where the game is decided): every item of the character's carried containers
//   (`is_carried`: bag, equipment, trade offer) moves in one record batch (`pack_into_record`) into the corpse's record
//   `corpses/<world>` part `c<id>` (the contract's container format; `<world>` is the contract's `GameWorld`, `<id>` a
//   fresh item uid, unique across worlds) together with its description part `c<id>-info` (title, place). A crash
//   leaves the items either on the character or in the corpse. Nothing transfers on the killing blow.
// - The corpse is a contract loot pile `loot_corpse_<id>` (look `Corpse`, title "<name>'s corpse") where the body fell,
//   with the contract's `LootPileRecord`: the `world_loot` window on it saves to the corpse's record, so taking an item
//   is one atomic write of the corpse and the bag.
// - Anyone may loot it at once (decided with the user 2026-11-28: no killer or party priority), the dead player's other
//   characters too; one looter at a time (`world_loot`'s rule).
// - Lifetime (`CorpseLootConfig::lifetime_seconds`, placeholder): when it is over, the corpse and everything left in it
//   are destroyed (decided with the user 2026-11-28): its records are deleted in one batch and the pile leaves; an open
//   window closes with it. An emptied corpse stays until then.
// - After a server restart the corpses of this world come back from their records (with their full lifetime again: the
//   remaining time is not saved).
// - A reset dungeon (the contract's `DungeonReset`: its gate closed, GDD section 3): the corpses in that area end at
//   once, as when their lifetime is over.
//
// Assertion: `assert.corpses <count>` (corpses this machine sees).
#pragma once

#include <cstdint>
#include <string>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/expedition.hpp"

namespace retreat::modules_corpse_loot {

// Placeholder numbers (insert before installing the module to change).
struct CorpseLootConfig {
    // How long a corpse lies before it and what is left in it are gone.
    float lifetime_seconds = 600.0F;
    // How near a character's feet must be to open it (horizontal metres).
    float reach = 2.0F;
};

// On a corpse pile, where the game is decided: its records and the ticks it has left.
struct Corpse {
    engine_store::RecordKey items;
    engine_store::RecordKey info;
    std::uint32_t ticks_left = 0;
};

// The owner of this world's corpse records.
[[nodiscard]] std::string corpse_record_owner(const gameplay_api::GameWorld& world);
// The entity name of corpse `id` (the pile is `loot_corpse_<id>`).
[[nodiscard]] std::string corpse_pile_name(std::uint64_t id);

// Adds corpses.
void install_corpse_loot(engine_api::App& app);

}  // namespace retreat::modules_corpse_loot
