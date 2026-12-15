// The module's own rolled-back and replicated state (timers in fixed ticks).
#pragma once

#include <cstdint>

#include "retreat_engine_api/net_state.hpp"

namespace retreat::modules_health {

// A standing target made by `health.add_dummy`: a player with no body and no controls, for scripts and for trying
// weapons. Real characters come from the module that spawns players.
struct HealthDummy {
    static constexpr engine_api::NetStateInfo net{.id = "health.dummy"};
};

// On a freshly spawned player: damage is ignored for this many more ticks.
struct SpawnProtection {
    std::uint32_t ticks_left = 0;

    static constexpr engine_api::NetStateInfo net{.id = "health.protection"};
    static void net_fields(auto& self, auto&& field) {
        field("ticks_left", self.ticks_left);
    }
    [[nodiscard]] bool operator==(const SpawnProtection&) const = default;
};

// How often the player came back: what tells one death or respawn from the next.
struct Life {
    std::uint32_t count = 0;

    static constexpr engine_api::NetStateInfo net{.id = "health.life"};
    static void net_fields(auto& self, auto&& field) {
        field("count", self.count);
    }
    [[nodiscard]] bool operator==(const Life&) const = default;
};

}  // namespace retreat::modules_health
