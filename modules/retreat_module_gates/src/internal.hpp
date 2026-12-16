// The module's systems, command handlers and local state, shared by its source files.
#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_module_gates/module.hpp"

namespace retreat::modules_gates {

inline constexpr std::string_view rank_widget = "gate_rank_text";

// The spawn clock (where the game is decided; a resource).
struct GateClock {
    // The first gate was handled (the clock runs from then on).
    bool started = false;
    // Ticks since the last spawn check.
    std::uint64_t ticks = 0;
    // Gates opened so far (numbers their names).
    std::uint64_t opened = 0;
    // Announcements made so far (numbers their names).
    std::uint64_t announced = 0;
};

// On a "boss defeated" announcement (where the game is decided): ticks it has left.
struct GateAnnouncement {
    std::uint32_t ticks_left = 0;
};

// A gate that has its look.
struct GateDressed {};

// ---- life.cpp ----
// Opens a gate at `spot` into `slot`, showing `shown` (where the game is decided). Errors name what to fix.
[[nodiscard]] std::expected<void, std::string> open_gate(engine_api::World& world, const GateSlot& slot,
                                                         const GateSpot& spot, gameplay_api::GateRank shown);
// Closes `gate`: everyone in its dungeon goes to the city with what they carry, the gate leaves and the dungeon is
// reset (where the game is decided).
void close_gate(engine_api::World& world, engine_api::Entity gate, const gameplay_api::AreaId& dungeon);
void run_gates(engine_api::World& world);
void clear_on_boss(engine_api::World& world);
void age_announcements(engine_api::World& world);
void publish_closed_dungeons(engine_api::World& world);

// ---- commands.cpp ----
engine_api::CommandResult open_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult close_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult spawn_now_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_count_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_gate_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_rank_text_command(engine_api::World& world, const engine_api::CommandArgs& args);

// ---- looks.cpp (render only) ----
void dress_gates(engine_api::World& world);
void show_rank_text(engine_api::World& world);

}  // namespace retreat::modules_gates
