#include "retreat_module_orbit_camera/module.hpp"

#include <cmath>
#include <cstddef>
#include <expected>
#include <numbers>
#include <utility>

#include "retreat_coresdk_math/trig.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/game_camera.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_engine_api/time.hpp"

namespace retreat::modules_orbit_camera {

namespace {

using engine_api::CommandArgs;
using engine_api::CommandResult;
using engine_api::World;

// Moves every camera named `state.camera`. Fails, moving none further, when the moved camera would be invalid.
[[nodiscard]] std::expected<void, std::string> place_cameras(World& world, const OrbitState& state) {
    const coresdk_math::Vec3 position = orbit_position(state);
    std::expected<void, std::string> result;
    world.for_each_named_in_name_order<engine_api::GameCamera>(
        [&](engine_api::Entity entity, engine_api::GameCamera& camera) {
            if (!result.has_value() || world.name_of(entity) != state.camera) {
                return;
            }
            engine_api::GameCamera moved = camera;
            moved.position = position;
            if (const auto valid = moved.validate(); !valid) {
                result = std::unexpected(valid.error());
                return;
            }
            camera = moved;
        });
    return result;
}

// Turns the angle by the held keys (right minus left) for one fixed tick, then places the camera.
void turn_orbit_camera(World& world) {
    std::optional<OrbitState>& state = world.resource<Orbit>().state;
    if (!state.has_value()) {
        return;
    }
    const auto& actions = world.resource<engine_api::InputActions>();
    const float direction =
        (actions.is_held("orbit_right") ? 1.0F : 0.0F) - (actions.is_held("orbit_left") ? 1.0F : 0.0F);
    state->angle_degrees +=
        direction * orbit_degrees_per_second * world.resource<engine_api::FixedTime>().timestep_seconds();
    // An invalid result keeps the camera where it is.
    if (const auto placed = place_cameras(world, *state); !placed) {
        return;
    }
}

// Stores `state` and moves the camera there now, so the effect shows without waiting a tick.
CommandResult apply_state(World& world, const CommandArgs& args, OrbitState state) {
    if (const auto placed = place_cameras(world, state); !placed) {
        return std::unexpected(args.failure(placed.error()));
    }
    world.resource<Orbit>().state = std::move(state);
    return engine_api::CommandOutcome::proceed();
}

CommandResult start_command(World& world, const CommandArgs& args) {
    if (const auto expected = args.expect_count(3); !expected) {
        return std::unexpected(expected.error());
    }
    const auto name = args.parse<std::string>(0, "camera");
    if (!name) {
        return std::unexpected(name.error());
    }
    const auto radius = args.parse<float>(1, "radius");
    if (!radius) {
        return std::unexpected(radius.error());
    }
    const auto height = args.parse<float>(2, "height");
    if (!height) {
        return std::unexpected(height.error());
    }
    if (!(std::isfinite(*radius) && *radius > 0.0F)) {
        return std::unexpected(
            args.failure("<radius> must be greater than 0, got " + engine_api::display_number(*radius)));
    }
    if (!std::isfinite(*height)) {
        return std::unexpected(
            args.failure("<height> must be a finite number, got " + engine_api::display_number(*height)));
    }
    std::size_t found = 0;
    coresdk_math::Vec3 center;
    world.for_each_named_in_name_order<engine_api::GameCamera>(
        [&](engine_api::Entity entity, const engine_api::GameCamera& camera) {
            if (world.name_of(entity) == *name) {
                center = camera.target;
                ++found;
            }
        });
    if (found == 0) {
        return std::unexpected(args.failure("no game camera is named `" + *name +
                                            "`; spawn an entity with a Name and a GameCamera first"));
    }
    if (found > 1) {
        return std::unexpected(
            args.failure("more than one game camera is named `" + *name + "`; give each camera a unique Name"));
    }
    return apply_state(world, args,
                       OrbitState{.camera = *name, .center = center, .radius = *radius, .height = *height});
}

CommandResult stop_command(World& world, const CommandArgs& args) {
    if (const auto expected = args.expect_count(0); !expected) {
        return std::unexpected(expected.error());
    }
    world.resource<Orbit>().state.reset();
    return engine_api::CommandOutcome::proceed();
}

CommandResult set_angle_command(World& world, const CommandArgs& args) {
    if (const auto expected = args.expect_count(1); !expected) {
        return std::unexpected(expected.error());
    }
    const auto degrees = args.parse<float>(0, "degrees");
    if (!degrees) {
        return std::unexpected(degrees.error());
    }
    if (!std::isfinite(*degrees)) {
        return std::unexpected(
            args.failure("<degrees> must be a finite number, got " + engine_api::display_number(*degrees)));
    }
    std::optional<OrbitState> state = world.resource<Orbit>().state;
    if (!state.has_value()) {
        return std::unexpected(
            args.failure("no orbit is running; start one with `orbit.start <camera> <radius> <height>`"));
    }
    state->angle_degrees = *degrees;
    return apply_state(world, args, *std::move(state));
}

}  // namespace

coresdk_math::Vec3 orbit_position(const OrbitState& state) {
    const float angle = state.angle_degrees * (std::numbers::pi_v<float> / 180.0F);
    return state.center + coresdk_math::Vec3{coresdk_math::sine(angle) * state.radius, state.height,
                                             coresdk_math::cosine(angle) * state.radius};
}

void install_orbit_camera(engine_api::App& app) {
    app.world().init_resource<Orbit>();
    engine_api::add_input_contract(app);
    engine_api::register_command(app, "orbit.start", "orbit.start <camera> <radius> <height>", &start_command);
    engine_api::register_command(app, "orbit.stop", "orbit.stop", &stop_command);
    engine_api::register_command(app, "orbit.set_angle", "orbit.set_angle <degrees>", &set_angle_command);
    engine_api::register_action(app, {.id = "orbit_left",
                                      .command_line = std::string(engine_api::held_only),
                                      .default_keys = {engine_api::InputKey::ArrowLeft}});
    engine_api::register_action(app, {.id = "orbit_right",
                                      .command_line = std::string(engine_api::held_only),
                                      .default_keys = {engine_api::InputKey::ArrowRight}});
    // After the input set: `is_held` is this tick's value on every platform.
    app.add_system(
        engine_api::Schedule::FixedUpdate,
        engine_api::system_desc("orbit_camera.turn", &turn_orbit_camera, {std::string(engine_api::input_actions_set)}));
}

}  // namespace retreat::modules_orbit_camera
