// The launcher's rolled-back and replicated state (port of state.rs).
#pragma once

#include <cstdint>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::modules_projectile_launcher {

// An exploded rocket stays this long, so every client hears of the explosion.
inline constexpr std::uint32_t linger_ticks = 16;

// On a player: what only the launcher needs; ammo and reload are in the contract's Weapons.
struct LauncherState {
    // Ticks until the next rocket.
    std::uint32_t cooldown_ticks = 0;
    // Rockets fired since the player appeared.
    std::uint32_t shots = 0;

    static constexpr engine_api::NetStateInfo net{.id = "projectile_launcher.state"};
    static void net_fields(auto& self, auto&& field) {
        field("cooldown_ticks", self.cooldown_ticks);
        field("shots", self.shots);
    }
    [[nodiscard]] bool operator==(const LauncherState&) const = default;
};

// A rocket, on its own entity; where it is is its NetPose.
struct Rocket {
    gameplay_api::PlayerId owner;
    // Unit vector of the flight.
    gameplay_api::Vec3 direction;
    // Ticks it has flown.
    std::uint32_t age = 0;
    // Ticks since it exploded; 0 while it flies.
    std::uint32_t exploded = 0;

    static constexpr engine_api::NetStateInfo net{.id = "projectile_launcher.rocket"};
    static void net_fields(auto& self, auto&& field) {
        field("owner", self.owner);
        field("direction", self.direction);
        field("age", self.age);
        field("exploded", self.exploded);
    }
};

}  // namespace retreat::modules_projectile_launcher
