// A character's rolled-back and replicated movement state.
#pragma once

#include <cstdint>
#include <optional>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::modules_character_movement {

// What a player wants this tick.
struct PlayerInput {
    // -1 left to 1 right.
    float strafe = 0.0F;
    // -1 back to 1 forward.
    float advance = 0.0F;
    bool sprint = false;
    bool jump = false;
    bool dash = false;

    static void net_fields(auto& self, auto&& field) {
        field("strafe", self.strafe);
        field("advance", self.advance);
        field("sprint", self.sprint);
        field("jump", self.jump);
        field("dash", self.dash);
    }
    [[nodiscard]] bool operator==(const PlayerInput&) const = default;
};

// On every controllable character.
struct MovementState {
    // The latest input; it stays until the next one arrives.
    PlayerInput input{};
    // Jump and dash act when the button goes down, so the previous tick's buttons are kept.
    bool jump_was_down = false;
    bool dash_was_down = false;
    // What the last tick's movement rule saw.
    bool grounded = false;
    std::uint32_t dash_ticks_left = 0;
    std::uint32_t dash_cooldown_ticks = 0;
    gameplay_api::Vec2 dash_direction{};
    // One dash per time in the air.
    bool air_dash_used = false;
    // The sprint was cancelled by an attack or ability (StopSprint): no sprint until the button is let go.
    bool sprint_cancelled = false;
    // Jumps and dashes so far: a rise is heard.
    std::uint32_t jumps = 0;
    std::uint32_t dashes = 0;

    static constexpr engine_api::NetStateInfo net{.id = "movement.state"};
    static void net_fields(auto& self, auto&& field) {
        field("input", self.input);
        field("jump_was_down", self.jump_was_down);
        field("dash_was_down", self.dash_was_down);
        field("grounded", self.grounded);
        field("dash_ticks_left", self.dash_ticks_left);
        field("dash_cooldown_ticks", self.dash_cooldown_ticks);
        field("dash_direction_x", self.dash_direction.x);
        field("dash_direction_y", self.dash_direction.y);
        field("air_dash_used", self.air_dash_used);
        field("sprint_cancelled", self.sprint_cancelled);
        field("jumps", self.jumps);
        field("dashes", self.dashes);
    }
    [[nodiscard]] bool operator==(const MovementState&) const = default;
};

// A resource: the view this machine's mouse has turned to, empty until its character exists. Not shared state: it
// travels to the simulation inside every input.
struct LocalAim {
    std::optional<gameplay_api::LookAngles> aim{};
};

}  // namespace retreat::modules_character_movement
