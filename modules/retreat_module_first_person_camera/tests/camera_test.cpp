// Replaces the tests of `crates/retreat_module_first_person_camera/tests/`.
#include <gtest/gtest.h>

#include <string>

#include "retreat_coresdk_math/trig.hpp"
#include "retreat_coresdk_math/vec3.hpp"
#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/game_camera.hpp"
#include "retreat_engine_api/render_smoothing.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/camera_view.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_first_person_camera/module.hpp"

namespace retreat::modules_first_person_camera {
namespace {

namespace api = engine_api;
using gameplay_api::LookAngles;
using gameplay_api::PlayerId;
using gameplay_api::Vec3;

struct Fixture {
    api::App app;
    api::Entity view;
    api::Entity player;

    Fixture() {
        // Declared by the engine's render smoothing in a real app.
        app.declare_set(api::Schedule::Update, api::set_desc(std::string(api::drawn_pose_systems_set)));
        install_first_person_camera(app);
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value());
        view = world().spawn_named("view").value_or(api::Entity{});
        world().add<api::GameCamera>(view, api::GameCamera::looking_at({0.0F, 10.0F, 10.0F}, {}));
        player = world().spawn_named("player_0").value_or(api::Entity{});
        world().add<PlayerId>(player, PlayerId{.value = 0});
        world().add<LookAngles>(player);
        world().add<api::Transform>(player, api::Transform{.translation = {0.0F, 0.9F, 0.0F}});
    }
    [[nodiscard]] api::World& world() {
        return app.world();
    }
    [[nodiscard]] std::string error_of(std::string_view line) {
        const auto result = api::run_command_line(world(), line);
        return result ? std::string() : result.error().message;
    }
    void ok(std::string_view line) {
        EXPECT_EQ(error_of(line), "") << line;
    }
    // One frame; stands in for the engine: every player is drawn where it is.
    api::GameCamera camera() {
        world().add<api::DrawnPose>(
            player, api::DrawnPose{.translation = world().get<const api::Transform>(player).translation});
        app.run_schedule(api::Schedule::Update);
        return world().get<const api::GameCamera>(view);
    }
    void move_player(Vec3 to) {
        world().get<api::Transform>(player).translation = to;
    }
    [[nodiscard]] bool seen_from_eyes() {
        return world().has<gameplay_api::SeenFromEyes>(player);
    }
};

void expect_near(Vec3 found, Vec3 expected) {
    EXPECT_NEAR(found.x, expected.x, 1.0e-5F);
    EXPECT_NEAR(found.y, expected.y, 1.0e-5F);
    EXPECT_NEAR(found.z, expected.z, 1.0e-5F);
}

TEST(FirstPersonCamera, TheCameraSitsAtTheEyesAndLooksAlongTheLook) {
    Fixture f;
    f.ok("first_person.follow view 0");
    const api::GameCamera placed = f.camera();
    // Feet at 0, the default human's eyes 1.6 m up, 0.12 m ahead (yaw 0 looks along -Z).
    expect_near(placed.position, {0.0F, 1.6F, -0.12F});
    expect_near(placed.target - placed.position, {0.0F, 0.0F, -1.0F});
    EXPECT_TRUE(f.seen_from_eyes());
    f.ok("assert.first_person_eyes view");
}

TEST(FirstPersonCamera, TheCameraTurnsAndPitchesWithTheLookButTheEyesOnlyTurn) {
    Fixture f;
    f.ok("first_person.follow view 0");
    const LookAngles look{.yaw = coresdk_math::half_pi, .pitch = -0.5F};
    f.world().add<LookAngles>(f.player, look);
    const api::GameCamera placed = f.camera();
    // Yaw +90 degrees looks along -X; the eyes stay at 1.6 m whatever the pitch.
    expect_near(placed.position, {-0.12F, 1.6F, 0.0F});
    expect_near(placed.target - placed.position, gameplay_api::view_direction(look));
}

TEST(FirstPersonCamera, AnotherCameraModuleTakesTheCameraOverAndBack) {
    Fixture f;
    f.ok("first_person.follow view 0");
    const api::GameCamera placed = f.camera();
    f.world().add<gameplay_api::CameraDriver>(f.view, gameplay_api::CameraDriver{.module = "third_person_camera"});
    f.move_player({5.0F, 0.9F, 0.0F});
    EXPECT_EQ(f.camera(), placed) << "left to the other module";
    EXPECT_FALSE(f.seen_from_eyes()) << "nobody is seen from the eyes any more";
    EXPECT_NE(f.error_of("assert.first_person_eyes view"), "");
    f.ok("first_person.follow view 0");
    expect_near(f.camera().position, {5.0F, 1.6F, -0.12F});
    EXPECT_TRUE(f.seen_from_eyes());
}

TEST(FirstPersonCamera, StoppingLeavesTheCameraAndClearsTheMark) {
    Fixture f;
    f.ok("first_person.follow view 0");
    const api::GameCamera placed = f.camera();
    f.ok("first_person.stop view");
    f.move_player({5.0F, 0.9F, 0.0F});
    EXPECT_EQ(f.camera(), placed);
    EXPECT_FALSE(f.seen_from_eyes());
    EXPECT_NE(f.error_of("first_person.follow nowhere").find("no camera named `nowhere`"), std::string::npos);
}

}  // namespace
}  // namespace retreat::modules_first_person_camera
