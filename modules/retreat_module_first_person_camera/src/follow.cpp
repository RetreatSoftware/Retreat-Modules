// Placing every following camera.
#include <algorithm>
#include <cmath>
#include <format>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "retreat_coresdk_math/vec3.hpp"
#include "retreat_engine_api/game_camera.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_engine_api/render_smoothing.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/camera_view.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_module_first_person_camera/module.hpp"

namespace retreat::modules_first_person_camera {
namespace {

namespace api = engine_api;
using gameplay_api::LookAngles;
using gameplay_api::PlayerId;
using gameplay_api::Vec3;

struct Followed {
    api::Entity entity;
    PlayerId player;
    Vec3 center;
    LookAngles look;
    bool seen = false;
};

}  // namespace

std::expected<void, std::string> FirstPersonConfig::validate() const {
    if (!(std::isfinite(forward) && forward >= 0.0F)) {
        return std::unexpected(std::format("forward must be 0 or more, got {}", api::display_number(forward)));
    }
    if (!(fov_degrees >= 1.0F && fov_degrees <= 179.0F)) {
        return std::unexpected(
            std::format("fov_degrees must be from 1 to 179, got {}", api::display_number(fov_degrees)));
    }
    return {};
}

Vec3 eye_position(Vec3 feet, LookAngles look, float eye_height, const FirstPersonConfig& config) {
    const Vec3 forward = gameplay_api::horizontal_axes(look.yaw).forward;
    return feet + Vec3{0.0F, eye_height, 0.0F} + (forward * config.forward);
}

// Asks the engine where each player is drawn: the camera follows the picture, not the tick.
void track_drawn_poses(api::World& world) {
    std::vector<std::pair<api::Entity, api::DrawnPose>> undrawn;
    world.for_each_named_in_name_order<const PlayerId, const api::Transform>(
        [&](api::Entity entity, const PlayerId&, const api::Transform& transform) {
            if (!world.has<api::DrawnPose>(entity)) {
                undrawn.emplace_back(
                    entity, api::DrawnPose{.translation = transform.translation, .rotation = transform.rotation});
            }
        });
    for (const auto& [entity, pose] : undrawn) {
        world.add<api::DrawnPose>(entity, pose);
    }
}

void place_cameras(api::World& world) {
    const auto local = gameplay_api::local_player_id(world.resource<const api::NetLocalClient>(),
                                                     world.resource<const gameplay_api::SoloPlayer>());
    const FirstPersonConfig config = world.resource<const FirstPersonConfig>();
    const auto size = world.resource<const gameplay_api::CharacterSize>();
    std::vector<std::pair<api::Entity, EyeCamera>> cameras;
    world.for_each_named_in_name_order<const api::GameCamera, const EyeCamera>(
        [&](api::Entity entity, const api::GameCamera&, const EyeCamera& follow) {
            const auto* driver = world.try_get<const gameplay_api::CameraDriver>(entity);
            if (driver != nullptr && driver->module == module_id) {
                cameras.emplace_back(entity, follow);
            }
        });
    std::vector<Followed> players;
    world.for_each_named_in_name_order<const PlayerId, const api::DrawnPose>(
        [&](api::Entity entity, const PlayerId& player, const api::DrawnPose& drawn) {
            if (world.has<api::RetiredEntity>(entity)) {
                return;
            }
            const auto* look = world.try_get<const LookAngles>(entity);
            players.push_back({.entity = entity,
                               .player = player,
                               .center = drawn.translation,
                               .look = look != nullptr ? *look : LookAngles{},
                               .seen = world.has<gameplay_api::SeenFromEyes>(entity)});
        });
    std::vector<api::Entity> seen_now;
    for (const auto& [camera, follow] : cameras) {
        const auto wanted = follow.player ? follow.player : local;
        const auto found = std::ranges::find_if(
            players, [&wanted](const Followed& player) { return wanted && player.player == *wanted; });
        if (found == players.end()) {
            continue;
        }
        seen_now.push_back(found->entity);
        const Vec3 position = eye_position(size.feet(found->center), found->look, size.eye_height, config);
        const api::GameCamera placed{.position = position,
                                     .target = position + gameplay_api::view_direction(found->look),
                                     .up = {0.0F, 1.0F, 0.0F},
                                     .projection = {.fov_degrees = config.fov_degrees}};
        if (world.get<const api::GameCamera>(camera) != placed) {
            world.add<api::GameCamera>(camera, placed);
        }
    }
    for (const Followed& player : players) {
        const bool wanted = std::ranges::find(seen_now, player.entity) != seen_now.end();
        if (wanted && !player.seen) {
            world.add<gameplay_api::SeenFromEyes>(player.entity);
        } else if (!wanted && player.seen) {
            world.remove<gameplay_api::SeenFromEyes>(player.entity);
        }
    }
}

}  // namespace retreat::modules_first_person_camera
