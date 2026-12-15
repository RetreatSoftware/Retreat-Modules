// A character's melee state (port of `state.rs`).
#pragma once

#include <cstdint>
#include <optional>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/attack_timing.hpp"
#include "retreat_gameplay_api/types.hpp"
#include "retreat_module_melee/combo.hpp"

namespace retreat::modules_melee {

// On every playing character (shared): the running combo step and the last swing.
struct MeleeState {
    // The combo step running (empty: free to start a combo).
    std::optional<ComboProgress> combo{};
    // Swings so far; a rise shows the swing on other machines.
    std::uint32_t swings = 0;
    // The last swing: where it went, how wide and how far.
    gameplay_api::Vec3 last_origin{};
    gameplay_api::Vec3 last_direction{};
    float last_arc_degrees = 0.0F;
    float last_reach = 0.0F;
    // Swings whose hit time came: equal to `swings` unless one is pending or was cancelled.
    std::uint32_t landed = 0;
    // The swing waiting for its hit time (contract PendingHit), with its weapon's damage.
    std::optional<gameplay_api::PendingHit> pending{};
    std::uint32_t pending_damage = 0;

    // 2: landed, pending, pending_damage (hits at the animation's hit time, 2026-12-01).
    // 3: combo replaces cooldown_ticks (the melee combo, 2026-12-08).
    static constexpr engine_api::NetStateInfo net{.id = "melee.state", .version = 3};
    static void net_fields(auto& self, auto&& field) {
        field("combo", self.combo);
        field("swings", self.swings);
        field("last_origin", self.last_origin);
        field("last_direction", self.last_direction);
        field("last_arc_degrees", self.last_arc_degrees);
        field("last_reach", self.last_reach);
        field("landed", self.landed);
        field("pending", self.pending);
        field("pending_damage", self.pending_damage);
    }
    [[nodiscard]] bool operator==(const MeleeState&) const = default;
};

}  // namespace retreat::modules_melee
