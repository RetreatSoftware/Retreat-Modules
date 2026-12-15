// The module's tuning numbers (port of config.rs). A game changes them by inserting the resource before installing.
#pragma once

#include <cstdint>
#include <expected>
#include <optional>

#include "retreat_gameplay_api/sound.hpp"

namespace retreat::modules_projectile_launcher {

struct LauncherConfig {
    // Hit points a direct hit removes (and the blast at its center).
    std::uint32_t damage = 80;
    // Hit points the blast removes at its edge.
    std::uint32_t edge_damage = 20;
    // How far from a body the explosion still hurts it, metres.
    float blast_radius = 3.0F;
    // Share of the damage the shooter takes from its own rocket, percent (0 to 100).
    std::uint32_t self_damage_percent = 50;
    // Flight speed, metres per second.
    float speed = 25.0F;
    // Size of the rocket, for its looks and for what it touches, metres.
    float rocket_radius = 0.15F;
    // A rocket that hits nothing explodes after this long.
    float lifetime_seconds = 4.0F;
    // Time between two rockets while the button is held.
    float fire_interval_seconds = 0.9F;
    // Rockets in a full magazine; the reserve is unlimited.
    std::uint32_t magazine = 4;
    // Time a reload takes. It starts by itself when the magazine is empty.
    float reload_seconds = 2.0F;
    // How far the aim looks for what the crosshair shows, metres.
    float aim_range = 100.0F;
    // Heard from where a rocket starts.
    std::optional<gameplay_api::SoundCue> launch_sound;
    // Heard from where it explodes.
    std::optional<gameplay_api::SoundCue> explosion_sound;
    // Heard by the reloading player.
    std::optional<gameplay_api::SoundCue> reload_sound;

    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, gameplay_api::GameplayError> validate() const;
};

}  // namespace retreat::modules_projectile_launcher
