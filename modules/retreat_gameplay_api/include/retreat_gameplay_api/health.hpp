// Hit points (port of `health.rs`). Whole numbers, so every machine computes the same result.
#pragma once

#include <cstdint>

#include "retreat_engine_api/net_state.hpp"

namespace retreat::gameplay_api {

// What one Health::apply_damage did.
struct DamageOutcome {
    // Hit points actually removed (never more than were left).
    std::uint32_t applied = 0;
    // True only for the damage that took the last hit point.
    bool killed = false;
    [[nodiscard]] bool operator==(const DamageOutcome&) const = default;
};

// A character's hit points. `current() == 0` is the one definition of "dead": there is no separate dead flag.
class Health {
public:
    Health() = default;
    // Full health. `max` is raised to 1 if 0, so a new character is never born dead.
    [[nodiscard]] static Health full(std::uint32_t max);

    [[nodiscard]] std::uint32_t current() const {
        return current_;
    }
    [[nodiscard]] std::uint32_t max() const {
        return max_;
    }
    [[nodiscard]] bool is_alive() const {
        return current_ > 0;
    }
    // Removes up to `amount` hit points. Damage to the dead does nothing.
    DamageOutcome apply_damage(std::uint32_t amount);
    // Restores up to `amount` hit points of the living; returns how many came back. The dead stay dead.
    std::uint32_t heal(std::uint32_t amount);
    // Back to full health (respawn, match restart).
    void restore() {
        current_ = max_;
    }
    // A new maximum (at least 1): the living keep their distance to the top, never below 1; the dead stay dead.
    void set_max(std::uint32_t max);

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.health"};
    static void net_fields(auto& self, auto&& field) {
        field("current", self.current_);
        field("max", self.max_);
    }
    [[nodiscard]] bool operator==(const Health&) const = default;

private:
    std::uint32_t current_ = 0;
    std::uint32_t max_ = 0;
};

// On a dead player: ticks until it respawns. Owned by the health module.
struct RespawnTimer {
    std::uint32_t ticks_left = 0;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.respawn"};
    static void net_fields(auto& self, auto&& field) {
        field("ticks_left", self.ticks_left);
    }
    [[nodiscard]] bool operator==(const RespawnTimer&) const = default;
};

}  // namespace retreat::gameplay_api
