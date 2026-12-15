// `first_person.*`.
#include <format>
#include <string>

#include "internal.hpp"
#include "retreat_coresdk_math/vec3.hpp"
#include "retreat_engine_api/game_camera.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_engine_api/render_smoothing.hpp"
#include "retreat_gameplay_api/camera_view.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_module_first_person_camera/module.hpp"

namespace retreat::modules_first_person_camera {
namespace {

namespace api = engine_api;
using gameplay_api::CameraDriver;
using gameplay_api::LookAngles;
using gameplay_api::PlayerId;
using gameplay_api::Vec3;

[[nodiscard]] std::expected<api::Entity, api::CommandError> find_camera(api::World& world,
                                                                        const api::CommandArgs& args) {
    const auto name = args.parse<std::string>(0, "camera");
    if (!name) {
        return std::unexpected(name.error());
    }
    const auto found = world.find_by_name(*name);
    if (!found || !world.has<api::GameCamera>(*found)) {
        return std::unexpected(args.failure(std::format("there is no camera named `{}`", *name)));
    }
    return *found;
}

[[nodiscard]] bool drives(api::World& world, api::Entity camera) {
    const auto* driver = world.try_get<const CameraDriver>(camera);
    return driver != nullptr && driver->module == module_id;
}

}  // namespace

api::CommandResult follow_command(api::World& world, const api::CommandArgs& args) {
    const bool has_player = args.count() > 1;
    if (const auto count = args.expect_count(has_player ? 2 : 1); !count) {
        return std::unexpected(count.error());
    }
    const auto camera = find_camera(world, args);
    if (!camera) {
        return std::unexpected(camera.error());
    }
    EyeCamera follow;
    if (has_player) {
        const auto player = args.parse<std::uint32_t>(1, "player");
        if (!player) {
            return std::unexpected(player.error());
        }
        follow.player = PlayerId{.value = *player};
    }
    world.add<EyeCamera>(*camera, follow);
    world.add<CameraDriver>(*camera, CameraDriver{.module = module_id});
    return api::CommandOutcome::proceed();
}

api::CommandResult stop_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto camera = find_camera(world, args);
    if (!camera) {
        return std::unexpected(camera.error());
    }
    world.remove<EyeCamera>(*camera);
    if (drives(world, *camera)) {
        world.remove<CameraDriver>(*camera);
    }
    return api::CommandOutcome::proceed();
}

// The camera is at the followed player's eyes (within 5 cm of where they are drawn) and looks along its look.
api::CommandResult assert_eyes_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto camera = find_camera(world, args);
    if (!camera) {
        return std::unexpected(camera.error());
    }
    const auto* follow = world.try_get<const EyeCamera>(*camera);
    if (follow == nullptr) {
        return std::unexpected(
            args.failure("the camera is not a first-person camera: run `first_person.follow <camera>` first"));
    }
    if (!drives(world, *camera)) {
        return std::unexpected(
            args.failure("another camera module drives this camera (a later `*.follow` took it over)"));
    }
    auto wanted = follow->player;
    if (!wanted) {
        wanted = gameplay_api::local_player_id(world.resource<const api::NetLocalClient>(),
                                               world.resource<const gameplay_api::SoloPlayer>());
    }
    std::optional<Vec3> center;
    LookAngles look{};
    world.for_each_named_in_name_order<const PlayerId, const api::DrawnPose>(
        [&](api::Entity entity, const PlayerId& player, const api::DrawnPose& drawn) {
            if (!center && wanted && player == *wanted) {
                center = drawn.translation;
                const auto* found = world.try_get<const LookAngles>(entity);
                look = found != nullptr ? *found : LookAngles{};
            }
        });
    if (!center) {
        return std::unexpected(args.failure("the camera follows no drawn player"));
    }
    const auto size = world.resource<const gameplay_api::CharacterSize>();
    const Vec3 eyes =
        eye_position(size.feet(*center), look, size.eye_height, world.resource<const FirstPersonConfig>());
    const float off = coresdk_math::length(world.get<const api::GameCamera>(*camera).position - eyes);
    if (off > 0.05F) {
        return std::unexpected(args.failure(std::format(
            "the camera is {} m from the eyes at [{}, {}, {}], expected at most 0.05", api::display_number(off),
            api::display_number(eyes.x), api::display_number(eyes.y), api::display_number(eyes.z))));
    }
    return api::CommandOutcome::proceed();
}

}  // namespace retreat::modules_first_person_camera
