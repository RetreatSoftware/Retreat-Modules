// The module's systems and command handlers, shared by its source files.
#pragma once

#include <map>
#include <optional>
#include <string>

#include "retreat_combat_kit/press.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_module_melee/state.hpp"

namespace retreat::modules_melee {

// What a body swings.
struct MeleeWeapon {
    // The name players read (`Bare hands` without a weapon).
    std::string name;
    gameplay_api::WeaponProfile profile;
};

// This machine's attack and block buttons, as far as they are remembered between ticks (a resource; not rolled back).
struct MeleeInputMemory {
    combat_kit::PressMemory attack;
    // A press seen while no swing could start (during a combo step): it chains the next step when the chain window
    // opens.
    bool attack_buffered = false;
    // The guard state last asked for and not yet seen.
    std::optional<bool> guard_asked;
};

// Heard swing counts by body name, with the entity they were heard from: a different entity of that name (a body that
// came back or was replaced) is a first sight again (a resource).
struct MeleeSoundsSeen {  // NOLINT(bugprone-exception-escape): the implicit move of std::map may allocate
    std::map<std::string, std::pair<engine_api::Entity, std::uint32_t>, std::less<>> swings;
};

// The melee weapon `body` swings: its main-hand melee weapon, bare hands when it holds none, or empty when it holds a
// bow or a staff (the `ranged` module's).
[[nodiscard]] std::optional<MeleeWeapon> melee_weapon(engine_api::World& world, engine_api::Entity body);

// State and timers (state.cpp).
void attach_state(engine_api::World& world);
void advance_timers(engine_api::World& world);
void drain_guards(engine_api::World& world);
// The swing that lands, and the lost ones (commands.cpp).
void land_pending_swings(engine_api::World& world);
void cancel_swings_of_the_hurt(engine_api::World& world);
// This machine's buttons (input.cpp).
void send_input(engine_api::World& world);
// Readout and sounds (looks.cpp, sounds.cpp).
void show_readout(engine_api::World& world);
void play_swing_sounds(engine_api::World& world);

// Commands (commands.cpp).
engine_api::CommandResult swing_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult guard_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_swings_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_landed_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_step_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_ready_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_guard_command(engine_api::World& world, const engine_api::CommandArgs& args);

}  // namespace retreat::modules_melee
