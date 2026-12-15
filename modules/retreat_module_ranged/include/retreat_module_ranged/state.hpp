// A character's ranged state (port of `RangedState` in `lib.rs`).
#pragma once

#include <cstdint>
#include <optional>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/attack_timing.hpp"

namespace retreat::modules_ranged {

// On every playing character (shared): the shot cooldown, the shots so far (counted when they leave, at the release
// time) and the shot waiting for its release.
struct RangedState {
    std::uint32_t cooldown_ticks = 0;
    std::uint32_t shots = 0;
    // The shots that were staff bolts (the rest were arrows), so every machine knows which sound a shot makes.
    std::uint32_t bolts = 0;
    // The shot waiting for its release time (contract PendingHit) and what it will be.
    std::optional<gameplay_api::PendingHit> pending{};
    bool pending_staff = false;
    std::uint32_t pending_damage = 0;
    float pending_reach = 0.0F;

    // 2: bolts (crawler phase 6). 3: the pending shot (release at the animation's time, 2026-12-01).
    static constexpr engine_api::NetStateInfo net{.id = "ranged.state", .version = 3};
    static void net_fields(auto& self, auto&& field) {
        field("cooldown_ticks", self.cooldown_ticks);
        field("shots", self.shots);
        field("bolts", self.bolts);
        field("pending", self.pending);
        field("pending_staff", self.pending_staff);
        field("pending_damage", self.pending_damage);
        field("pending_reach", self.pending_reach);
    }
    [[nodiscard]] bool operator==(const RangedState&) const = default;
};

}  // namespace retreat::modules_ranged
