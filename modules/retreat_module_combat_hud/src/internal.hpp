// What the HUD's source files share. Not public.
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_module_combat_hud/config.hpp"
#include "retreat_module_combat_hud/match_view.hpp"

namespace retreat::modules_combat_hud {

// This machine's running hit marker. Not shared state.
struct HitMarker {
    // The hit count last seen; empty before the player has a weapon.
    std::optional<std::uint32_t> seen;
    std::uint32_t ticks_left = 0;
    // Started and not yet on screen: a frame can cover more ticks than the marker lasts, and it must still be seen for
    // one frame.
    bool unshown = false;
};

// This machine's kill feed.
struct ShownKills {
    KillFeed feed;
};

// This machine's notice of what its player just picked up. Not shared state.
struct PickupNotice {
    // The player's count last seen; empty before it has a record.
    std::optional<std::uint32_t> seen;
    std::uint32_t ticks_left = 0;
    std::vector<gameplay_api::ItemStack> taken;
};

// Switched on by `hud.scoreboard on`, as the held button is.
struct ScoreboardSwitch {
    bool on = false;
};

void register_widgets(engine_api::App& app, const CombatHudConfig& config);
void time_hit_marker(engine_api::World& world);
void time_kill_feed(engine_api::World& world);
void time_pickup_notice(engine_api::World& world);
void show_hud(engine_api::World& world);

engine_api::CommandResult scoreboard_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_shown_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_text_command(engine_api::World& world, const engine_api::CommandArgs& args);

}  // namespace retreat::modules_combat_hud
