// The rifle's rolled-back and replicated state (port of state.rs). Ammo and reload are in the contract's Weapons.
#pragma once

#include <cstdint>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::modules_rifle {

struct RifleState {
    // Ticks until the next shot.
    std::uint32_t cooldown_ticks = 0;

    static constexpr engine_api::NetStateInfo net{.id = "rifle.state"};
    static void net_fields(auto& self, auto&& field) {
        field("cooldown_ticks", self.cooldown_ticks);
    }
    [[nodiscard]] bool operator==(const RifleState&) const = default;
};

// The player's last shot, so that every machine can show it.
struct RifleShot {
    // Shots fired since the player appeared; a rise is a new shot.
    std::uint32_t count = 0;
    // The eyes it left from.
    gameplay_api::Vec3 from;
    // What it hit, or the end of its range.
    gameplay_api::Vec3 to;

    static constexpr engine_api::NetStateInfo net{.id = "rifle.shot"};
    static void net_fields(auto& self, auto&& field) {
        field("count", self.count);
        field("from", self.from);
        field("to", self.to);
    }
};

}  // namespace retreat::modules_rifle
