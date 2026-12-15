#include <gtest/gtest.h>

#include <cmath>
#include <string>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/game_camera.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_module_orbit_camera/module.hpp"

// Replaces the Rust tests of crates/retreat_module_orbit_camera (src/lib.rs and tests/).
namespace retreat::modules_orbit_camera {
namespace {

using coresdk_math::Vec3;

void expect_near(const Vec3& actual, const Vec3& expected, float tolerance) {
    EXPECT_NEAR(actual.x, expected.x, tolerance);
    EXPECT_NEAR(actual.y, expected.y, tolerance);
    EXPECT_NEAR(actual.z, expected.z, tolerance);
}

struct Harness {
    engine_api::App app;

    engine_api::World& world() {
        return app.world();
    }
    // Empty on success, else the error text.
    std::string run(const std::string& line) {
        const auto result = engine_api::run_command_line(world(), line);
        return result.has_value() ? std::string() : result.error().message;
    }

    engine_api::Entity cam{};

    Harness() {
        install_orbit_camera(app);
        EXPECT_TRUE(app.finish().has_value());
        cam = world().spawn_named("cam").value_or(engine_api::Entity{});
        world().add<engine_api::GameCamera>(cam, engine_api::GameCamera::looking_at({0.0F, 4.0F, 8.0F}, {}));
    }
    Vec3 position() {
        return world().get<engine_api::GameCamera>(cam).position;
    }
    float angle() {
        return world().resource<Orbit>().state.value_or(OrbitState{}).angle_degrees;
    }
    // Runs `ticks` fixed ticks with `held` down (set directly, as the input set would).
    void hold(engine_api::InputKey held, int ticks) {
        world().resource<engine_api::InputActions>().update_held([&](engine_api::InputKey key) { return key == held; });
        for (int tick = 0; tick < ticks; ++tick) {
            app.run_schedule(engine_api::Schedule::FixedUpdate);
        }
    }
};

OrbitState state(float angle_degrees) {
    return {
        .camera = "cam", .center = {1.0F, 0.0F, 2.0F}, .radius = 8.0F, .height = 4.0F, .angle_degrees = angle_degrees};
}

TEST(OrbitCamera, AngleZeroIsOnPlusZAndNinetyIsOnPlusX) {
    expect_near(orbit_position(state(0.0F)), {1.0F, 4.0F, 10.0F}, 1.0e-5F);
    expect_near(orbit_position(state(90.0F)), {9.0F, 4.0F, 2.0F}, 1.0e-5F);
}

TEST(OrbitCamera, TheDistanceToTheCenterStaysTheRadiusAtAnyAngle) {
    for (const float angle : {0.0F, 33.0F, 180.0F, 271.5F, 720.0F}) {
        const Vec3 position = orbit_position(state(angle));
        EXPECT_NEAR(std::hypot(position.x - 1.0F, position.z - 2.0F), 8.0F, 1.0e-4F) << angle;
        EXPECT_EQ(position.y, 4.0F);
    }
}

TEST(OrbitCamera, StartPlacesTheCameraOnPlusZAroundItsTarget) {
    Harness game;
    EXPECT_EQ(game.run("orbit.start cam 6 3"), "");
    expect_near(game.position(), {0.0F, 3.0F, 6.0F}, 1.0e-5F);
    expect_near(game.world().get<engine_api::GameCamera>(game.cam).target, {}, 0.0F);
}

TEST(OrbitCamera, SetAngleMovesTheCameraAndStopEndsTheOrbit) {
    Harness game;
    EXPECT_EQ(game.run("orbit.start cam 6 3"), "");
    EXPECT_EQ(game.run("orbit.set_angle 90"), "");
    expect_near(game.position(), {6.0F, 3.0F, 0.0F}, 1.0e-5F);
    EXPECT_EQ(game.run("orbit.stop"), "");
    EXPECT_FALSE(game.world().resource<Orbit>().state.has_value());
}

TEST(OrbitCamera, AHeldKeyTurnsTheCameraAFixedAmountPerTick) {
    Harness game;
    EXPECT_EQ(game.run("orbit.start cam 6 3"), "");
    game.hold(engine_api::InputKey::ArrowRight, 64);
    EXPECT_NEAR(game.angle(), orbit_degrees_per_second, 1.0e-3F);
    expect_near(game.position(), {6.0F, 3.0F, 0.0F}, 1.0e-3F);
    game.hold(engine_api::InputKey::ArrowLeft, 64);
    EXPECT_NEAR(game.angle(), 0.0F, 1.0e-3F);
}

TEST(OrbitCamera, NothingMovesWhenNoKeyIsHeld) {
    Harness game;
    EXPECT_EQ(game.run("orbit.start cam 6 3"), "");
    game.hold(engine_api::InputKey::Space, 10);
    EXPECT_EQ(game.angle(), 0.0F);
}

TEST(OrbitCamera, ErrorsNameTheCommandTheBadValueAndTheFix) {
    Harness game;
    const auto has = [](const std::string& error, const char* part) { return error.find(part) != std::string::npos; };
    EXPECT_TRUE(has(game.run("orbit.start nobody 6 3"), "no game camera is named `nobody`"));
    EXPECT_TRUE(has(game.run("orbit.start cam 0 3"), "<radius> must be greater than 0"));
    EXPECT_TRUE(has(game.run("orbit.set_angle 10"), "no orbit is running"));
    EXPECT_TRUE(has(game.run("orbit.start cam 6"), "usage: orbit.start"));
}

TEST(OrbitCamera, TheActionsAreBoundToTheArrowKeysAndRunNoCommand) {
    Harness game;
    const auto& actions = game.world().resource<engine_api::InputActions>();
    EXPECT_EQ(actions.keys("orbit_left"), std::vector<engine_api::InputKey>{engine_api::InputKey::ArrowLeft});
    EXPECT_EQ(actions.keys("orbit_right"), std::vector<engine_api::InputKey>{engine_api::InputKey::ArrowRight});
    EXPECT_FALSE(actions.command_line("orbit_left").has_value());
}

}  // namespace
}  // namespace retreat::modules_orbit_camera
