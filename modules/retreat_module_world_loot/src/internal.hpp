// The module's systems, command handlers and local state, shared by its source files.
#pragma once

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/loot.hpp"
#include "retreat_gameplay_api/types.hpp"
#include "retreat_module_world_loot/module.hpp"

namespace retreat::modules_world_loot {

using gameplay_api::Vec3;

inline constexpr std::string_view loot_panel = "world_loot";

// On an open loot container (server only): the name of the pile it shows.
struct OpenLootPile {
    std::string pile;
};

// The hits and attacks of this tick, read once for every channel (a resource).
struct ChannelEvents {
    // Bodies that lost hit points this tick.
    std::vector<engine_api::Entity> hurt;
    // Bodies that started an attack or an ability this tick.
    std::vector<engine_api::Entity> attackers;
};

// The items that were in this machine's player's loot window in the last tick (a resource).
struct ItemsInWindow {  // NOLINT(bugprone-exception-escape): MSVC's std containers allocate when moved
    std::set<gameplay_api::ItemUid> items;
};

// The look a pile was given.
struct PileDressed {
    gameplay_api::LootLook look = gameplay_api::LootLook::Chest;
    bool full = false;
};

// ---- commands.cpp ----
// The nearest pile whose reach covers `body`'s feet (ties by name).
[[nodiscard]] std::optional<engine_api::Entity> pile_in_reach(engine_api::World& world, engine_api::Entity body);
// Opens `pile` for `body` now (a completed loot channel, or the press inside a safe area); a failure is the player's
// item notice.
void open_now(engine_api::World& world, engine_api::Entity body, engine_api::Entity pile);
engine_api::CommandResult open_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult close_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult use_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult put_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_open_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_closed_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_piles_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_items_command(engine_api::World& world, const engine_api::CommandArgs& args);

// ---- channel.cpp ----
[[nodiscard]] Vec3 feet_of(engine_api::World& world, engine_api::Entity body);
// Ticks the channel for `pile` takes: 0 inside a safe area (the pile opens at the press).
[[nodiscard]] std::uint32_t channel_ticks(engine_api::World& world, engine_api::Entity pile);
void cancel_channel(engine_api::World& world, engine_api::Entity body, std::string_view text);
void read_events(engine_api::World& world);
void run_channels(engine_api::World& world);

// ---- sync.cpp ----
// Closes loot container `id`: its items stay in the pile, the window goes, the pile is free.
void close_loot(engine_api::World& world, const gameplay_api::ContainerId& id);
void follow_open_piles(engine_api::World& world);

// ---- sounds.cpp ----
void play_take_sounds(engine_api::World& world);

// ---- looks.cpp (render only) ----
void dress_piles(engine_api::World& world);
void show_panel(engine_api::World& world);

}  // namespace retreat::modules_world_loot
