// The module's systems, command handlers and local state, shared by its source files.
#pragma once

#include <cstdint>
#include <iostream>
#include <string_view>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/entity.hpp"
#include "retreat_engine_api/name.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/interaction.hpp"
#include "retreat_module_extraction_portals/module.hpp"

namespace retreat::modules_extraction_portals {

// A spawn that fails names the entity and says why; the contract has no logger, so it goes to stderr like the other
// module diagnostics. Silently skipping it would leave the object missing with no trace.
inline void report_spawn_failure(const std::string& name, const engine_api::NameError& error) {
    std::cerr << "error: extraction_portals: cannot spawn `" << name << "`: " << error.message << '\n';
}

// Ticks since the module started and how many portals were opened (numbers the names). Where the game is decided.
struct PortalClock {
    std::uint64_t ticks = 0;
    std::uint64_t opened = 0;
};

// The hits and attacks of this tick, read once for every channel (a resource).
struct ChannelEvents {
    std::vector<engine_api::Entity> hurt{};
    std::vector<engine_api::Entity> attackers{};
};

// On a body: the highest extraction count this machine has heard (the first sight is silent).
struct ExtractionsHeard {
    std::uint32_t count = 0;
};

// A portal that has its look.
struct PortalDressed {};

// ---- portals.cpp ----
void age_portals(engine_api::World& world);
void open_at_bosses(engine_api::World& world);
void close_in_reset_dungeons(engine_api::World& world);
engine_api::CommandResult open_now_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult open_only_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_portals_command(engine_api::World& world, const engine_api::CommandArgs& args);

// ---- channel.cpp ----
void read_events(engine_api::World& world);
void run_channels(engine_api::World& world);
engine_api::CommandResult use_command(engine_api::World& world, const engine_api::CommandArgs& args);

// ---- sounds.cpp ----
void attach_extractions(engine_api::World& world);
void play_extraction_sounds(engine_api::World& world);
// Counts an extraction of `body` arriving at `feet`.
void count_extraction(engine_api::World& world, engine_api::Entity body, gameplay_api::Vec3 feet);

// ---- looks.cpp (render only) ----
void dress_portals(engine_api::World& world);
void show_panel(engine_api::World& world);

}  // namespace retreat::modules_extraction_portals
