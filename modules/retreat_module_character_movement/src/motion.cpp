// The movement rule. Only + - * / and sqrt (and CoreSDK's trig through horizontal_axes), so every machine computes the
// same bits.
#include "retreat_module_character_movement/motion.hpp"

#include <cfloat>
#include <cmath>

#include "retreat_coresdk_math/scalar.hpp"
#include "retreat_coresdk_math/vec3.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/time.hpp"

namespace retreat::modules_character_movement {
namespace {

namespace math = coresdk_math;
using gameplay_api::Vec2;
using gameplay_api::Vec3;

[[nodiscard]] float dot2(Vec2 a, Vec2 b) {
    return (a.x * b.x) + (a.y * b.y);
}

[[nodiscard]] Vec2 scaled(Vec2 a, float factor) {
    return {a.x * factor, a.y * factor};
}

[[nodiscard]] Vec3 normalize_or_zero(Vec3 a) {
    const float inverse = 1.0F / math::length(a);
    return std::isfinite(inverse) && inverse > 0.0F ? a * inverse : Vec3{};
}

[[nodiscard]] Vec2 apply_friction(Vec2 velocity, const MovementConfig& config, float dt) {
    const float speed = std::sqrt(dot2(velocity, velocity));
    if (speed <= FLT_EPSILON) {
        return {};
    }
    const float drop = math::max_of(speed, config.stop_speed) * config.ground_friction * dt;
    return scaled(velocity, math::max_of(speed - drop, 0.0F) / speed);
}

// Adds speed along `direction` until the speed in that direction is `target`; `strength` sets how much one tick may
// add.
[[nodiscard]] Vec2 accelerate(Vec2 velocity, Vec2 direction, float target, float strength, float acceleration,
                              float dt) {
    const float missing = target - dot2(velocity, direction);
    if (missing <= 0.0F) {
        return velocity;
    }
    const float added = math::min_of(acceleration * strength * dt, missing);
    return {velocity.x + (direction.x * added), velocity.y + (direction.y * added)};
}

// An attack that holds its swinger still (speed_percent 0, the melee combo): no slide, no steering, no jump and no
// dash (a dash in progress ends); in the air it still falls. Friction alone let the character slide on for several
// metres, which read as moving while attacking.
[[nodiscard]] Vec3 held_still(MovementState& state, const MovementStep& step, const MovementConfig& config, float dt) {
    state.dash_ticks_left = 0;
    const float vertical =
        state.grounded ? 0.0F : math::max_of(step.velocity.y - (config.gravity * dt), -config.max_fall_speed);
    return {0.0F, vertical, 0.0F};
}

}  // namespace

Vec3 step_movement(MovementState& state, const MovementStep& step, const MovementConfig& config) {
    const float dt = static_cast<float>(step.tick) / 1.0e9F;
    PlayerInput input = step.can_act ? state.input : PlayerInput{};
    if (!input.sprint) {
        state.sprint_cancelled = false;
    }
    input.sprint = input.sprint && step.can_sprint && step.speed_percent >= 100 && !state.sprint_cancelled;
    const bool jump_pressed = input.jump && !state.jump_was_down;
    const bool dash_pressed = input.dash && !state.dash_was_down;
    state.jump_was_down = input.jump;
    state.dash_was_down = input.dash;

    state.dash_cooldown_ticks = state.dash_cooldown_ticks > 0 ? state.dash_cooldown_ticks - 1 : 0;
    state.grounded = step.grounded;
    if (state.grounded) {
        state.air_dash_used = false;
    }
    if (step.can_act && step.speed_percent == 0) {
        return held_still(state, step, config, dt);
    }

    const gameplay_api::GroundAxes axes = gameplay_api::horizontal_axes(step.yaw);
    Vec3 wish = (axes.right * input.strafe) + (axes.forward * input.advance);
    if (const float squared = math::length_squared(wish); squared > 1.0F) {
        const float length = std::sqrt(squared);
        wish = {wish.x / length, wish.y / length, wish.z / length};
    }
    const std::uint32_t percent = step.speed_percent < 100 ? step.speed_percent : 100;
    const float wish_speed = math::length(wish) * (input.sprint ? config.sprint_speed : config.walk_speed) *
                             static_cast<float>(percent) / 100.0F;
    const Vec3 direction = normalize_or_zero(wish);
    const Vec2 wish_direction{direction.x, direction.z};

    if (dash_pressed && step.can_dash && state.dash_cooldown_ticks == 0 && (state.grounded || !state.air_dash_used)) {
        // Towards the movement keys, or where the character faces.
        state.dash_direction = wish_direction == Vec2{} ? Vec2{axes.forward.x, axes.forward.z} : wish_direction;
        state.dash_ticks_left = gameplay_api::ticks_from_seconds(config.dash_seconds, step.tick);
        state.dash_cooldown_ticks = gameplay_api::ticks_from_seconds(config.dash_cooldown_seconds, step.tick);
        state.air_dash_used = !state.grounded;
        ++state.dashes;
    }
    if (state.dash_ticks_left > 0 && step.can_act) {
        --state.dash_ticks_left;
        // After the last dash tick the character continues at its normal speed.
        const float speed = state.dash_ticks_left > 0 ? config.dash_speed : wish_speed;
        const Vec2 flat = scaled(state.dash_direction, speed);
        return {flat.x, 0.0F, flat.y};
    }
    state.dash_ticks_left = 0;

    Vec2 flat{step.velocity.x, step.velocity.z};
    float vertical = 0.0F;
    if (state.grounded && jump_pressed) {
        // The speed that reaches `jump_height` against gravity.
        vertical = std::sqrt(2.0F * config.gravity * config.jump_height);
        state.grounded = false;
        ++state.jumps;
        flat = accelerate(flat, wish_direction, wish_speed, wish_speed, config.air_acceleration, dt);
    } else if (state.grounded) {
        // The engine's stepping lays this along the ground and down steps.
        flat = apply_friction(flat, config, dt);
        flat = accelerate(flat, wish_direction, wish_speed, wish_speed, config.ground_acceleration, dt);
    } else {
        vertical = math::max_of(step.velocity.y - (config.gravity * dt), -config.max_fall_speed);
        const float capped = math::min_of(wish_speed, config.air_wish_speed);
        flat = accelerate(flat, wish_direction, capped, wish_speed, config.air_acceleration, dt);
    }
    return {flat.x, vertical, flat.y};
}

Vec2 dodge_relative_to_look(Vec2 direction, float yaw) {
    const gameplay_api::GroundAxes axes = gameplay_api::horizontal_axes(yaw);
    const Vec3 world{direction.x, 0.0F, direction.y};
    const Vec2 relative{math::dot(world, axes.right), math::dot(world, axes.forward)};
    const float inverse = 1.0F / std::sqrt(dot2(relative, relative));
    return std::isfinite(inverse) && inverse > 0.0F ? scaled(relative, inverse) : Vec2{};
}

}  // namespace retreat::modules_character_movement
