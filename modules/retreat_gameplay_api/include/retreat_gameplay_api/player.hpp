// Who a player is and how big a player character is (port of `player.rs`).
#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::gameplay_api {

// Most players in one match.
inline constexpr std::size_t max_players = 8;

// How big every player character of the game is, in metres: its body (an upright capsule), what a shot can hit and
// where it looks from. A game with smaller characters inserts its own before adding any module (the same on the
// server and every client). The default is a human. A resource.
struct CharacterSize {
    float radius = 0.35F;
    // Total height from feet to top; at least twice the radius.
    float height = 1.8F;
    // Height of the eyes above the feet.
    float eye_height = 1.6F;

    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, GameplayError> validate() const;
    // Half the height of the straight part of the capsule.
    [[nodiscard]] float capsule_half_height() const {
        return height / 2.0F - radius;
    }
    // A character entity's Transform is the middle of its body. This is it for feet at `feet`.
    [[nodiscard]] Vec3 center(Vec3 feet) const {
        return feet + Vec3{0.0F, height / 2.0F, 0.0F};
    }
    // Where the feet of a character with its Transform at `center` are.
    [[nodiscard]] Vec3 feet(Vec3 center) const {
        return center - Vec3{0.0F, height / 2.0F, 0.0F};
    }
    // Where the eyes of a character with its Transform at `center` are.
    [[nodiscard]] Vec3 eye(Vec3 center) const {
        return feet(center) + Vec3{0.0F, eye_height, 0.0F};
    }
    [[nodiscard]] bool operator==(const CharacterSize&) const = default;
};

// Identifies a player for the whole session; the value is the network client id. The player's character entity
// carries it as a component and is named player_entity_name().
struct PlayerId {
    std::uint32_t value = 0;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.player"};
    static void net_fields(auto& self, auto&& field) {
        field("value", self.value);
    }
    [[nodiscard]] auto operator<=>(const PlayerId&) const = default;
};

// The entity name of a player's character: `player_<id>`.
[[nodiscard]] std::string player_entity_name(PlayerId player);

}  // namespace retreat::gameplay_api
