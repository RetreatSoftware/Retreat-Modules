// Placing every following camera.
#include <cfloat>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "retreat_coresdk_math/vec3.hpp"
#include "retreat_engine_api/game_camera.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/physics_queries.hpp"
#include "retreat_engine_api/render_smoothing.hpp"
#include "retreat_engine_api/retired.hpp"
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

struct Followed {
    api::Entity entity;
    PlayerId player;
    Vec3 center;
    LookAngles look;
};

[[nodiscard]] std::vector<Followed> drawn_players(api::World& world) {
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
                               .look = look != nullptr ? *look : LookAngles{}});
        });
    return players;
}

// How far from `from` towards `to` a ball of the wall margin gets.
[[nodiscard]] Vec3 unblocked(api::World& world, Vec3 from, Vec3 to, const std::vector<api::Entity>& ignored,
                             const ShoulderConfig& config) {
    const Vec3 path = to - from;
    const float length = coresdk_math::length(path);
    if (length <= FLT_EPSILON) {
        return to;
    }
    const auto hit = api::cast_shape(world, api::ShapeCast{.shape = api::PhysicsShape::ball(config.wall_margin),
                                                           .origin = from,
                                                           .direction = path,
                                                           .max_distance = length,
                                                           .exclude = ignored});
    return hit ? from + (path * (1.0F / length) * hit->distance) : to;
}

}  // namespace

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
    const ShoulderConfig config = world.resource<const ShoulderConfig>();
    // Another camera module's follow command took the camera over: leave it to that module.
    std::vector<std::pair<api::Entity, ShoulderCamera>> cameras;
    world.for_each_named_in_name_order<const api::GameCamera, const ShoulderCamera>(
        [&](api::Entity entity, const api::GameCamera&, const ShoulderCamera& follow) {
            const auto* driver = world.try_get<const gameplay_api::CameraDriver>(entity);
            if (driver == nullptr || driver->module == module_id) {
                cameras.emplace_back(entity, follow);
            }
        });
    if (cameras.empty()) {
        return;
    }
    const std::vector<Followed> players = drawn_players(world);
    std::vector<api::Entity> characters;
    characters.reserve(players.size());
    for (const Followed& player : players) {
        characters.push_back(player.entity);
    }
    for (const auto& [camera, follow] : cameras) {
        const auto wanted = follow.player ? follow.player : local;
        const Followed* found = nullptr;
        for (const Followed& player : players) {
            if (wanted && player.player == *wanted) {
                found = &player;
                break;
            }
        }
        if (found == nullptr) {
            continue;
        }
        const Vec3 feet = world.resource<const gameplay_api::CharacterSize>().feet(found->center);
        const ShoulderPoints points = shoulder_points(feet, found->look, follow.side, config);
        const Vec3 shoulder = unblocked(world, points.pivot, points.shoulder, characters, config);
        const Vec3 back = points.camera - points.shoulder;
        const Vec3 behind = unblocked(world, shoulder, shoulder + back, characters, config);
        const float close = closeness(coresdk_math::length(behind - shoulder), config);
        Vec3 position = behind;
        LookAngles view = found->look;
        if (close > 0.0F) {
            // Pushed against a wall: over the head instead of the shoulder, looking down.
            const Vec3 beside = ((shoulder - points.pivot) * (1.0F - close)) + (behind - shoulder);
            const Vec3 level = unblocked(world, points.pivot, points.pivot + beside, characters, config);
            const Vec3 raised = level + Vec3{0.0F, config.close_lift * close, 0.0F};
            position = unblocked(world, level, raised, characters, config);
            view = tilted(found->look, close, config);
        }
        const api::GameCamera placed{.position = position,
                                     .target = position + gameplay_api::view_direction(view),
                                     .up = {0.0F, 1.0F, 0.0F},
                                     .projection = {.fov_degrees = config.fov_degrees}};
        if (world.get<const api::GameCamera>(camera) != placed) {
            world.add<api::GameCamera>(camera, placed);
        }
    }
}

}  // namespace retreat::modules_third_person_camera
