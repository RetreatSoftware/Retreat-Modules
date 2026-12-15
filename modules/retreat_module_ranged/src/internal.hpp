// The module's systems and command handlers, shared by its source files.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <utility>

#include "retreat_combat_kit/press.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_module_ranged/state.hpp"

namespace retreat::modules_ranged {

// How far above the body's middle a shot leaves (about the chest).
inline constexpr float shot_height = 0.3F;

// This machine's attack button, as far as it is remembered between ticks (a resource; not rolled back).
struct RangedInputMemory {
    combat_kit::PressMemory attack;
};

// Heard (shot count, bolt count) by body name, with the entity they were heard from: a different entity of that name
// is a first sight again (a resource).
struct RangedSoundsSeen {  // NOLINT(bugprone-exception-escape): the implicit move of std::map may allocate
    std::map<std::string, std::pair<engine_api::Entity, std::pair<std::uint32_t, std::uint32_t>>, std::less<>> counts;
};

// The bow or staff in `body`'s main hand: its name and profile.
[[nodiscard]] std::optional<std::pair<std::string, gameplay_api::WeaponProfile>> ranged_weapon(engine_api::World& world,
                                                                                               engine_api::Entity body);

void attach_state(engine_api::World& world);
void advance_timers(engine_api::World& world);
void release_pending_shots(engine_api::World& world);
void cancel_shots_of_the_hurt(engine_api::World& world);
void send_input(engine_api::World& world);
void show_readout(engine_api::World& world);
void dress_projectiles(engine_api::World& world);
void play_shot_sounds(engine_api::World& world);

engine_api::CommandResult shoot_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_shots_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_projectiles_command(engine_api::World& world, const engine_api::CommandArgs& args);

}  // namespace retreat::modules_ranged
