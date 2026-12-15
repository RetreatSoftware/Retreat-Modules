// Between this module's files.
#pragma once

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/spawn.hpp"

namespace retreat::modules_player_spawn {

// A resource: how many characters entered the world on this machine (the server): numbers body names.
struct CharacterEntries {
    std::uint64_t count = 0;
};
// A resource: how many bodies started lingering on this machine (numbers their player ids).
struct LingerCount {
    std::uint64_t count = 0;
};
// A resource: ticks counted towards the next autosave.
struct AutosaveTicks {
    std::uint64_t count = 0;
};

// The one place this module writes warnings (modules have no logger).
void warn(std::string_view message);

// Where the feet of every character are.
[[nodiscard]] std::vector<gameplay_api::Vec3> occupied_feet(engine_api::World& world);

// Systems (module.cpp orders them).
void spawn_joined_clients(engine_api::World& world);
void remove_left_clients(engine_api::World& world);
void handle_disconnected_characters(engine_api::World& world);
void remove_left_characters(engine_api::World& world);
void spawn_entered_characters(engine_api::World& world);
void autosave_places(engine_api::World& world);
void count_down_lingering(engine_api::World& world);

// Saves where the body `entity` is, as its character's place (only where there are records). A pending teleport counts
// as where it is.
void save_place(engine_api::World& world, engine_api::Entity entity);
// Saves `place` as the place of the character of body `entity` (only where there are records).
void save_place_at(engine_api::World& world, engine_api::Entity entity, gameplay_api::SpawnPoint place);

// A body whose player stopped playing: lingers outside a safe area, else is saved and removed.
void leave_or_linger(engine_api::World& world, engine_api::Entity body);
// The lingering body of `character`, if there is one.
[[nodiscard]] std::optional<engine_api::Entity> lingering_body(engine_api::World& world,
                                                               const gameplay_api::CharacterId& character);
// Gives a lingering body back to `player` (logging in during the linger).
void take_back(engine_api::World& world, engine_api::Entity body, gameplay_api::PlayerId player);

// Command handlers.
engine_api::CommandResult join_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult solo_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult leave_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult set_linger_seconds_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_count_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_lingering_command(engine_api::World& world, const engine_api::CommandArgs& args);

}  // namespace retreat::modules_player_spawn
