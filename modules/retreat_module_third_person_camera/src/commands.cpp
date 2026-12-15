// `shoulder.*`.
#include <format>
#include <string>
#include <vector>

#include "internal.hpp"
#include "retreat_coresdk_math/vec3.hpp"
#include "retreat_engine_api/game_camera.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/camera_view.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_module_third_person_camera/module.hpp"
#include "retreat_module_third_person_camera/placement.hpp"

namespace retreat::modules_third_person_camera {
namespace {

namespace api = engine_api;
using gameplay_api::CameraDriver;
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
    ShoulderCamera follow;
    if (has_player) {
        const auto player = args.parse<std::uint32_t>(1, "player");
        if (!player) {
            return std::unexpected(player.error());
        }
        follow.player = PlayerId{.value = *player};
    }
    world.add<ShoulderCamera>(*camera, follow);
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
    world.remove<ShoulderCamera>(*camera);
    const auto* driver = world.try_get<const CameraDriver>(*camera);
    if (driver != nullptr && driver->module == module_id) {
        world.remove<CameraDriver>(*camera);
    }
    return api::CommandOutcome::proceed();
}

api::CommandResult swap_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    std::vector<api::Entity> cameras;
    world.for_each_named_in_name_order<const ShoulderCamera>(
        [&](api::Entity entity, const ShoulderCamera&) { cameras.push_back(entity); });
    for (const api::Entity camera : cameras) {
        auto& follow = world.get<ShoulderCamera>(camera);
        follow.side = -follow.side;
    }
    return api::CommandOutcome::proceed();
}

// The distance from the followed player's pivot (head) to the camera.
api::CommandResult assert_distance_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(3); !count) {
        return std::unexpected(count.error());
    }
    const auto camera = find_camera(world, args);
    if (!camera) {
        return std::unexpected(camera.error());
    }
    const auto least = args.parse<float>(1, "least metres");
    if (!least) {
        return std::unexpected(least.error());
    }
    const auto most = args.parse<float>(2, "most metres");
    if (!most) {
        return std::unexpected(most.error());
    }
    const Vec3 position = world.get<const api::GameCamera>(*camera).position;
    const auto* follow = world.try_get<const ShoulderCamera>(*camera);
    auto wanted = follow != nullptr ? follow->player : std::nullopt;
    if (!wanted) {
        wanted = gameplay_api::local_player_id(world.resource<const api::NetLocalClient>(),
                                               world.resource<const gameplay_api::SoloPlayer>());
    }
    std::optional<Vec3> center;
    world.for_each_named_in_name_order<const PlayerId, const api::Transform>(
        [&](api::Entity, const PlayerId& player, const api::Transform& transform) {
            if (!center && wanted && player == *wanted) {
                center = transform.translation;
            }
        });
    if (!center) {
        return std::unexpected(args.failure("the camera follows no player"));
    }
    const float height = world.resource<const ShoulderConfig>().pivot_height;
    const Vec3 feet = world.resource<const gameplay_api::CharacterSize>().feet(*center);
    const float distance = coresdk_math::length(position - (feet + Vec3{0.0F, height, 0.0F}));
    if (!(distance >= *least && distance <= *most)) {
        return std::unexpected(args.failure(std::format("the camera is {} m from the head, expected {} to {}",
                                                        api::display_number(distance), api::display_number(*least),
                                                        api::display_number(*most))));
    }
    return api::CommandOutcome::proceed();
}

}  // namespace retreat::modules_third_person_camera
