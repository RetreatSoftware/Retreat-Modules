// Replaces the tests of `crates/retreat_module_third_person_camera/tests/`: casts are faked. Real walls are checked by
// the verify scripts.
#include <gtest/gtest.h>

#include <cmath>
#include <optional>
#include <string>

#include "retreat_coresdk_math/trig.hpp"
#include "retreat_coresdk_math/vec3.hpp"
#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/game_camera.hpp"
#include "retreat_engine_api/physics_queries.hpp"
#include "retreat_engine_api/render_smoothing.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/camera_view.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_module_third_person_camera/module.hpp"
#include "retreat_module_third_person_camera/placement.hpp"

namespace retreat::modules_third_person_camera {
namespace {

namespace api = engine_api;
using gameplay_api::LookAngles;
using gameplay_api::PlayerId;
using gameplay_api::Vec3;

using Shape = std::optional<api::CastHit> (*)(api::World&, const api::ShapeCast&);

std::optional<api::CastHit> nothing(api::World& /*world*/, const api::ShapeCast& /*cast*/) {
    return std::nullopt;
}

// A wall 1 m behind the head (at z 1).
std::optional<api::CastHit> wall_behind(api::World& /*world*/, const api::ShapeCast& cast) {
    const float travel = (1.0F - cast.origin.z) * coresdk_math::length(cast.direction) / cast.direction.z;
    if (!(travel >= 0.0F && travel <= cast.max_distance)) {
        return std::nullopt;
    }
    return api::CastHit{.entity = {}, .name = "wall", .distance = travel, .point = {}, .normal = {0.0F, 0.0F, -1.0F}};
}

// A wall right at the character's back.
std::optional<api::CastHit> wall_at_the_back(api::World& /*world*/, const api::ShapeCast& cast) {
    const float length = coresdk_math::length(cast.direction);
    const float travel = (0.15F - cast.origin.z) * length / cast.direction.z;
    if (!(cast.direction.z > 0.0F && travel <= cast.max_distance)) {
        return std::nullopt;
    }
    return api::CastHit{
        .entity = {}, .name = "wall", .distance = std::fmax(travel, 0.0F), .point = {}, .normal = {0.0F, 0.0F, -1.0F}};
}

struct Fixture {
    api::App app;
    api::Entity view;
    api::Entity player;

    explicit Fixture(Shape shape = &nothing) {
        app.world().insert_resource(api::PhysicsCaster{.shape = shape});
        // Declared by the engine's render smoothing in a real app.
        app.declare_set(api::Schedule::Update, api::set_desc(std::string(api::drawn_pose_systems_set)));
        install_third_person_camera(app);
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
};

void expect_near(Vec3 found, Vec3 expected) {
    EXPECT_NEAR(found.x, expected.x, 1.0e-5F);
    EXPECT_NEAR(found.y, expected.y, 1.0e-5F);
    EXPECT_NEAR(found.z, expected.z, 1.0e-5F);
}

TEST(ShoulderCameraModule, TheCameraSitsBehindTheRightShoulderAndCanSwap) {
    Fixture f;
    f.ok("shoulder.follow view 0");
    const api::GameCamera placed = f.camera();
    expect_near(placed.position, {0.6F, 1.5F, 3.5F});
    expect_near(placed.target - placed.position, {0.0F, 0.0F, -1.0F});
    f.ok("shoulder.swap");
    EXPECT_NEAR(f.camera().position.x, -0.6F, 1.0e-5F);
}

TEST(ShoulderCameraModule, AWallPullsTheCameraInUpAndDown) {
    Fixture f(&wall_behind);
    f.ok("shoulder.follow view 0");
    const api::GameCamera placed = f.camera();
    // 1 m of the configured 3.5 is free: half way to the close view.
    EXPECT_NEAR(placed.position.z, 1.0F, 1.0e-5F);
    EXPECT_GT(placed.position.y, 1.8F) << "rises";
    EXPECT_LT(placed.position.x, 0.4F) << "moves over the head";
    EXPECT_LT(placed.target.y, placed.position.y - 0.2F) << "tilts";
}

TEST(ShoulderCameraModule, AgainstAWallTheCharacterStaysInThePicture) {
    Fixture f(&wall_at_the_back);
    f.ok("shoulder.follow view 0");
    const api::GameCamera placed = f.camera();
    const Vec3 forward = placed.target - placed.position;
    // The top of the head is inside the vertical field of view.
    const Vec3 head = Vec3{0.0F, 1.8F, 0.0F} - placed.position;
    const float cosine =
        coresdk_math::dot(forward, head) / (coresdk_math::length(forward) * coresdk_math::length(head));
    const float degrees = std::acos(cosine) * 180.0F / coresdk_math::pi;
    EXPECT_LT(degrees, ShoulderConfig{}.fov_degrees / 2.0F);
}

TEST(ShoulderCameraModule, WithoutAPlayerArgumentItWaitsForTheLocalPlayer) {
    Fixture f;
    f.ok("shoulder.follow view");
    EXPECT_EQ(f.camera().position, (Vec3{0.0F, 10.0F, 10.0F}));
    f.world().resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = 0};
    EXPECT_NEAR(f.camera().position.z, 3.5F, 1.0e-5F);
    f.ok("shoulder.stop view");
    EXPECT_FALSE(f.world().has<gameplay_api::CameraDriver>(f.view));
}

TEST(ShoulderCameraModule, ErrorsNameTheMissingCamera) {
    Fixture f;
    EXPECT_NE(f.error_of("shoulder.follow other").find("no camera named `other`"), std::string::npos);
}

TEST(ShoulderCameraModule, ACameraAnotherCameraModuleTookOverIsLeftAlone) {
    Fixture f;
    f.ok("shoulder.follow view 0");
    const api::GameCamera placed = f.camera();
    f.world().add<gameplay_api::CameraDriver>(f.view, gameplay_api::CameraDriver{.module = "first_person_camera"});
    f.move_player({5.0F, 0.9F, 0.0F});
    EXPECT_EQ(f.camera(), placed);
    f.ok("shoulder.follow view 0");
    EXPECT_NEAR(f.camera().position.x, 5.6F, 1.0e-5F);
}

TEST(ShoulderRules, ClosenessGrowsFromTheComfortableDistanceToTheShoulder) {
    const ShoulderConfig config;
    EXPECT_EQ(closeness(config.close_distance, config), 0.0F);
    EXPECT_EQ(closeness(10.0F, config), 0.0F);
    EXPECT_EQ(closeness(0.0F, config), 1.0F);
    EXPECT_EQ(closeness(config.close_distance / 2.0F, config), 0.5F);
}

TEST(ShoulderRules, LookingUpLowersTheCamera) {
    const ShoulderPoints points = shoulder_points({}, {.yaw = 0.0F, .pitch = 0.5F}, 1.0F, ShoulderConfig{});
    EXPECT_EQ(points.pivot, (Vec3{0.0F, 1.5F, 0.0F}));
    EXPECT_LT(points.camera.y, points.pivot.y);
    EXPECT_GT(points.camera.z, 0.0F);
}

}  // namespace
}  // namespace retreat::modules_third_person_camera
