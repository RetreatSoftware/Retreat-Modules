// The module's tuning numbers (port of the Rust `EntryPortalsConfig`).
#pragma once

#include <expected>
#include <optional>

#include "retreat_gameplay_api/sound.hpp"

namespace retreat::modules_entry_portals {

// A game changes these by inserting the resource before installing the module. Placeholder numbers.
struct EntryPortalsConfig {
    // How long an arrival is protected (the bible: 4 s).
    float protection_seconds = 4.0F;
    // How long an arrival stays announced.
    float announcement_seconds = 20.0F;
    // How long after arriving a character may still leave through the entrance (the user's 5 s).
    float way_out_seconds = 5.0F;
    // How long entering a dungeon through a city portal is channeled (the user's 2 s; 0: at the press). Moving, being
    // hit or attacking cancels it.
    float enter_seconds = 2.0F;
    // How long leaving through the entrance is channeled (like entering; 0: at the press). It may start only while the
    // way out is open.
    float leave_seconds = 2.0F;
    // How far the feet may drift while channeling before it is cancelled as "moved" (metres).
    float cancel_move_metres = 0.3F;
    // A trip through a portal, heard where the character arrives (empty: silent).
    std::optional<gameplay_api::SoundCue> portal_sound{};

    // What is wrong, naming the field (the text starts with the field name).
    [[nodiscard]] std::expected<void, gameplay_api::GameplayError> validate() const;
    [[nodiscard]] bool operator==(const EntryPortalsConfig&) const = default;
};

}  // namespace retreat::modules_entry_portals
