// The module's tuning numbers (port of config.rs). A game changes them by inserting the resource before installing.
#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>

#include "retreat_engine_api/ui_color.hpp"
#include "retreat_gameplay_api/sound.hpp"

namespace retreat::modules_combat_hud {

struct CombatHudConfig {
    // How long the hit marker stays.
    float hit_marker_seconds = 0.2F;
    std::string hit_marker_text = "HIT";
    float font_size = 28.0F;
    // Width of the crosshair in pixels.
    float crosshair_size = 24.0F;
    // Text size of the scoreboard (up to a line per player, so smaller than the rest).
    float scoreboard_font_size = 22.0F;
    // How long a death stays in the kill feed.
    float kill_feed_seconds = 4.0F;
    // Most deaths in the kill feed at once.
    std::uint32_t kill_feed_lines = 4;
    // How long what was just picked up is named.
    float pickup_seconds = 2.0F;
    // Behind every text, so it reads over a bright scene. Lines of one corner share one box.
    engine_api::SrgbColor panel{0.0F, 0.0F, 0.0F, 0.85F};
    // Heard by this machine's player with the hit marker.
    std::optional<gameplay_api::SoundCue> hit_sound;

    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, gameplay_api::GameplayError> validate() const;
};

}  // namespace retreat::modules_combat_hud
