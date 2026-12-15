// Placeholder numbers and switches (port of `CrawlerHealthConfig`).
#pragma once

#include <cstdint>
#include <expected>
#include <optional>

#include "retreat_gameplay_api/sound.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::modules_crawler_health {

// A game changes these by inserting the resource before installing the module.
struct CrawlerHealthConfig {
    // Hit points of a character without CharacterStats (no progression module).
    std::uint32_t base_max_health = 100;
    // The test heal from clients and its panel (off by default; a testbed turns it on).
    bool test_commands = false;
    // The percent of lost hit points that slowly come back by themselves (placeholder).
    std::uint32_t recovery_percent = 30;
    // Hit points per second that recovery gives back (placeholder; very slow).
    float recovery_per_second = 0.5F;
    // Seconds a player is stunned by a hit that took hit points (contract HitStun; the game gives its hit reaction
    // clip's length). 0: never stunned.
    float hit_stun_seconds = 0.0F;
    // A hit that took hit points without killing, heard from the one hit.
    std::optional<gameplay_api::SoundCue> hit_sound{};
    // A hit a raised guard stopped, heard from the one who blocked.
    std::optional<gameplay_api::SoundCue> block_sound{};
    // A death, heard where it happened (this machine's own death: everywhere).
    std::optional<gameplay_api::SoundCue> death_sound{};

    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, gameplay_api::GameplayError> validate() const;
    [[nodiscard]] bool operator==(const CrawlerHealthConfig&) const = default;
};

}  // namespace retreat::modules_crawler_health
