// What the HUD shows for a given state, and how its text is colored (port of view.rs and looks.rs). Pure.
#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/ui_color.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/weapon.hpp"

namespace retreat::modules_combat_hud {

// What this machine's player has; each part is absent when no module provides it.
struct HudInput {
    std::optional<gameplay_api::Health> health;
    std::optional<gameplay_api::Weapons> weapons;
    std::optional<gameplay_api::Inventory> inventory;
    // What the running pickup notice names.
    std::vector<gameplay_api::ItemStack> taken;
    gameplay_api::ItemCatalog catalog;
    std::optional<gameplay_api::RespawnTimer> respawn;
    // The hit marker is running.
    bool hit = false;
    // The scoreboard covers the middle of the screen: nothing else is shown there.
    bool covered = false;
    // Length of one tick.
    engine_api::DurationNs timestep_ns = engine_api::default_fixed_timestep_ns;
};

// What is shown: empty (or false) hides the widget.
struct HudView {
    bool crosshair = false;
    // One line per carried weapon, in kind order; empty hides them all.
    std::vector<std::pair<gameplay_api::WeaponKind, std::string>> ammo;
    // One line per carried item to use, in catalog order.
    std::vector<std::string> items;
    // What was just picked up (pickup_lines); empty when nothing was.
    std::vector<std::string> pickups;
    bool hit = false;
    std::optional<std::string> health;
    std::optional<std::string> respawn;
    [[nodiscard]] bool operator==(const HudView&) const = default;
};

[[nodiscard]] HudView hud_view(const HudInput& input);

// What was just picked up, one line per item: `+30 Rifle rounds`. Amounts of one item are summed.
[[nodiscard]] std::vector<std::string> pickup_lines(const std::vector<gameplay_api::ItemStack>& taken,
                                                    const gameplay_api::ItemCatalog& catalog);

// A player's color as text on the panel: mixed towards white.
[[nodiscard]] engine_api::SrgbColor readable(engine_api::SrgbColor color);

}  // namespace retreat::modules_combat_hud
