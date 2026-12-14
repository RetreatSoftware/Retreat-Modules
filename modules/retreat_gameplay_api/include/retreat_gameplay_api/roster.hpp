// Who players are on screen: a name and a color each, so a character and its HUD lines match (port of `roster.rs`).
#pragma once

#include <cstddef>
#include <expected>
#include <string>
#include <vector>

#include "retreat_engine_api/ui_color.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::gameplay_api {

// One player's name and color.
struct RosterEntry {
    std::string name;
    engine_api::SrgbColor color;
    [[nodiscard]] bool operator==(const RosterEntry&) const = default;
};

// The game's players: player `id` is entry `id % size`. The default is eight color names in their colors; a game
// inserts its own before adding any module, the same value on every machine. A resource, not shared state.
struct PlayerRoster {
    std::vector<RosterEntry> entries = default_entries();

    [[nodiscard]] static std::vector<RosterEntry> default_entries();
    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, GameplayError> validate() const;
    // Where `player`'s entry is in the list. The roster must not be empty (validate).
    [[nodiscard]] std::size_t index_of(PlayerId player) const {
        return player.value % entries.size();
    }
    [[nodiscard]] const std::string& name(PlayerId player) const {
        return entries[index_of(player)].name;
    }
    [[nodiscard]] engine_api::SrgbColor color(PlayerId player) const {
        return entries[index_of(player)].color;
    }
};

}  // namespace retreat::gameplay_api
