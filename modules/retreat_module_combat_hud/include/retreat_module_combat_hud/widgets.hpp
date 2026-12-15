// The HUD's widget ids (port of widgets.rs). The engine stacks widgets of one corner in id order, so the ids of a group
// sort in the order they are read.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "retreat_gameplay_api/weapon.hpp"

namespace retreat::modules_combat_hud {

inline constexpr std::string_view crosshair_widget = "hud_crosshair";
inline constexpr std::string_view hit_widget = "hud_hit";
inline constexpr std::string_view health_widget = "hud_health";
inline constexpr std::string_view respawn_widget = "hud_respawn";
inline constexpr std::string_view clock_widget = "hud_match_clock";
inline constexpr std::string_view result_widget = "hud_match_banner";
inline constexpr std::string_view score_head_widget = "hud_match_score_head";

// The ammo line of one weapon.
[[nodiscard]] constexpr std::string_view ammo_widget(gameplay_api::WeaponKind kind) {
    return kind == gameplay_api::WeaponKind::Rifle ? "hud_ammo_rifle" : "hud_ammo_launcher";
}

// The ids of the numbered lines, made once at startup (a resource).
struct HudLines {
    // `hud_match_score_row0`..: one per possible player.
    std::vector<std::string> score_rows;
    // `hud_kill0`..: one per line of the kill feed.
    std::vector<std::string> kills;
    // `hud_item0`..: one per item of the catalog that is used from the inventory.
    std::vector<std::string> items;
    // `hud_pickup0`..: one per item of the catalog, for the notice of what was picked up.
    std::vector<std::string> pickups;
};

}  // namespace retreat::modules_combat_hud
