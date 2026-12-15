// The module's tuning numbers (port of the Rust `ExtractionPortalsConfig`).
#pragma once

#include <cstdint>
#include <expected>
#include <optional>

#include "retreat_gameplay_api/sound.hpp"

namespace retreat::modules_extraction_portals {

// A game changes these by inserting the resource before installing the module. Placeholder numbers.
struct ExtractionPortalsConfig {
    // How often each dungeon may open a portal.
    float check_seconds = 30.0F;
    // The chance (0 to 100) that a check opens one.
    std::uint32_t open_chance_percent = 50;
    // How long a portal stays open.
    float lifetime_seconds = 90.0F;
    // Most portals open at once in one area.
    std::uint32_t max_open_per_area = 1;
    // How near a character's feet must come (horizontal metres).
    float reach = 1.5F;
    // How long extracting is channeled with the progress bar (the user's 4 s, placeholder; 0: at the press). Moving,
    // being hit, attacking or the portal closing cancels it.
    float channel_seconds = 4.0F;
    // How far the feet may drift while channeling before it is cancelled as "moved" (metres).
    float cancel_move_metres = 0.3F;
    // Tell the whole dungeon (decided with the user: on). Off: only those near see it.
    bool announced = true;
    // An extraction, heard where the character arrives (empty: silent).
    std::optional<gameplay_api::SoundCue> extraction_sound{};
    // How long the portal that opens where a boss fell stays open (the GDD's 10 min, until its gate closes).
    float boss_portal_seconds = 600.0F;

    // What is wrong, naming the field (the text starts with the field name).
    [[nodiscard]] std::expected<void, gameplay_api::GameplayError> validate() const;
    [[nodiscard]] bool operator==(const ExtractionPortalsConfig&) const = default;
};

}  // namespace retreat::modules_extraction_portals
