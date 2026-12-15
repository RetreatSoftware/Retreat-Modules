// An ability waiting for its effect's time (port of `PendingCast` in `cast.rs`).
#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/attack_timing.hpp"

namespace retreat::modules_abilities {

// What PendingCast waits for.
struct CastWaiting {
    gameplay_api::PendingHit hit{};
    std::string ability{};
    // The caster's cast count when it started (effect ids).
    std::uint32_t casts = 0;

    static void net_fields(auto& self, auto&& field) {
        field("hit", self.hit);
        field("ability", self.ability);
        field("casts", self.casts);
    }
    [[nodiscard]] bool operator==(const CastWaiting&) const = default;
};

// On every caster (shared; rolled back and replicated): the ability that waits for its effect time.
struct PendingCast {
    std::optional<CastWaiting> pending{};

    static constexpr engine_api::NetStateInfo net{.id = "abilities.pending_cast"};
    static void net_fields(auto& self, auto&& field) {
        field("pending", self.pending);
    }
    [[nodiscard]] bool operator==(const PendingCast&) const = default;
};

}  // namespace retreat::modules_abilities
