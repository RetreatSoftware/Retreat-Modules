// Who acts and who may be hurt (port of `who.rs`).
#pragma once

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/stats.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::combat_kit {

// This machine's player's body, if it has one (empty on a server).
[[nodiscard]] std::optional<engine_api::Entity> local_body(engine_api::World& world);

// Alive: has hit points left (a combatant without Health counts as alive).
[[nodiscard]] bool is_alive(engine_api::World& world, engine_api::Entity entity);

// Whether `entity` is reeling from a hit (the contract's HitStun): it may start nothing.
[[nodiscard]] bool is_hit_stunned(engine_api::World& world, engine_api::Entity entity);

// Every live combatant without hit points (what a cast should pass through).
[[nodiscard]] std::vector<engine_api::Entity> dead_combatants(engine_api::World& world);

// The rules of the area at `position`, if the map has areas there.
[[nodiscard]] std::optional<gameplay_api::AreaRules> area_rules_at(engine_api::World& world,
                                                                   gameplay_api::Vec3 position);

// Whether `attacker` may hurt `target` now: the target is a living combatant (it has a CombatFaction), is not the
// attacker or protected, and the contract's can_harm allows it in the target's area (party members never hurt each
// other).
[[nodiscard]] bool may_harm(engine_api::World& world, std::optional<engine_api::Entity> attacker,
                            engine_api::Entity target);

// The entity named `name` (not a removed one).
[[nodiscard]] std::optional<engine_api::Entity> named(engine_api::World& world, std::string_view name);

// A body's power in percent for melee, ranged or spells (100 without stats).
[[nodiscard]] std::uint32_t power_of(engine_api::World& world, engine_api::Entity body,
                                     std::uint32_t (*pick)(const gameplay_api::CharacterStats&));

}  // namespace retreat::combat_kit
