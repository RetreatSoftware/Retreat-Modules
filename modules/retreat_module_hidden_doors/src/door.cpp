// The door's shared state, its names, the pure reach and roll rules, and the systems that keep the door entities and
// the pieces' Intangible in step with it.
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>

#include "internal.hpp"
#include "retreat_coresdk_math/vec3.hpp"
#include "retreat_engine_api/intangible.hpp"
#include "retreat_engine_api/net_interest.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/gate.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/time.hpp"

namespace retreat::modules_hidden_doors {

namespace api = engine_api;

std::string piece_entity_name(std::string_view piece) {
    return "arena/" + std::string(piece);
}

std::string door_entity_name(std::string_view piece) {
    return "hidden_door_" + std::string(piece);
}

std::string door_look_name(std::string_view piece) {
    return door_entity_name(piece) + "/look";
}

std::optional<float> distance_to_piece(const api::Transform& piece, Vec3 half_extents, Vec3 feet, float reach) {
    const Vec3 local = coresdk_math::inverse_rotate(piece.rotation, feet - piece.translation);
    if (local.y < -half_extents.y - reach || local.y > half_extents.y) {
        return std::nullopt;
    }
    const float outside_x = std::max(std::abs(local.x) - half_extents.x, 0.0F);
    const float outside_z = std::max(std::abs(local.z) - half_extents.z, 0.0F);
    return std::sqrt(outside_x * outside_x + outside_z * outside_z);
}

coresdk_math::Quat RollPose::rotation() const {
    return coresdk_math::quat_from_axis_angle(axis, angle);
}

RollPose roll_pose(float fraction, Vec3 direction, float distance, float radius) {
    const float t = std::clamp(fraction, 0.0F, 1.0F);
    const float eased = t * t * (3.0F - 2.0F * t);
    const float covered = distance * eased;
    const Vec3 turned = coresdk_math::cross(Vec3{0.0F, 1.0F, 0.0F}, direction);
    return RollPose{.offset = direction * covered,
                    .axis = coresdk_math::normalize_or(turned, Vec3{1.0F, 0.0F, 0.0F}),
                    .angle = radius > 0.0F ? covered / radius : 0.0F};
}

std::uint32_t roll_ticks_total(api::World& world, const HiddenDoor& door) {
    return std::max<std::uint32_t>(
        gameplay_api::ticks_from_seconds(door.roll_seconds, world.resource<api::FixedTime>().timestep_ns()), 1);
}

float roll_fraction(api::World& world, const HiddenDoorState& state) {
    if (!state.open) {
        return 0.0F;
    }
    const HiddenDoor* door = world.resource<HiddenDoorsConfig>().door(state.piece);
    if (door == nullptr) {
        return 0.0F;
    }
    const auto total = roll_ticks_total(world, *door);
    return std::clamp(static_cast<float>(state.roll_ticks) / static_cast<float>(total), 0.0F, 1.0F);
}

std::optional<api::Entity> piece_entity(api::World& world, const std::string& piece) {
    const std::string name = piece_entity_name(piece);
    const auto is_piece = [&](api::Entity entity) {
        return !world.has<api::RetiredEntity>(entity) && world.has<api::PhysicsBody>(entity);
    };
    if (const auto found = world.find_by_name(name); found && is_piece(*found)) {
        return *found;
    }
    // `find_by_name` finds nothing when two entities share the name (a retired one and a live one).
    for (const api::Entity entity : world.holders_of<api::PhysicsBody>()) {
        if (world.name_of(entity) == name && is_piece(entity)) {
            return entity;
        }
    }
    return std::nullopt;
}

std::optional<std::pair<api::Transform, Vec3>> piece_box(api::World& world, api::Entity entity) {
    const auto* transform = world.try_get<const api::Transform>(entity);
    const auto* body = world.try_get<const api::PhysicsBody>(entity);
    if (transform == nullptr || body == nullptr || body->shape.type != api::PhysicsShapeType::Cuboid) {
        return std::nullopt;
    }
    return std::pair{*transform, body->shape.half_extents};
}

std::map<std::string, std::pair<api::Entity, HiddenDoorState>> doors_here(api::World& world) {
    std::map<std::string, std::pair<api::Entity, HiddenDoorState>> found;
    for (const api::Entity entity : world.holders_of<HiddenDoorState>()) {
        if (world.has<api::RetiredEntity>(entity) || world.has<api::RemoveNetEntity>(entity)) {
            continue;
        }
        const auto& state = world.get<HiddenDoorState>(entity);
        found.emplace(state.piece, std::pair{entity, state});
    }
    return found;
}

void open_door(api::World& world, api::Entity door) {
    auto* held = world.try_get<HiddenDoorState>(door);
    if (held == nullptr || held->open) {
        return;
    }
    HiddenDoorState state = *held;
    state.open = true;
    state.roll_ticks = 0;
    ++state.opened;
    world.add<HiddenDoorState>(door, std::move(state));
}

void close_door(api::World& world, api::Entity door) {
    auto* held = world.try_get<HiddenDoorState>(door);
    if (held == nullptr || !held->open) {
        return;
    }
    HiddenDoorState state = *held;
    state.open = false;
    state.roll_ticks = 0;
    world.add<HiddenDoorState>(door, std::move(state));
}

// Where the game is decided: spawns the door entity of every configured door whose piece exists.
void spawn_doors(api::World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    const HiddenDoorsConfig config = world.resource<HiddenDoorsConfig>();
    if (config.doors.empty()) {
        return;
    }
    const auto existing = doors_here(world);
    for (const HiddenDoor& door : config.doors) {
        if (existing.contains(door.piece)) {
            continue;
        }
        const auto piece = piece_entity(world, door.piece);
        if (!piece) {
            continue;
        }
        const auto box = piece_box(world, *piece);
        if (!box) {
            if (world.resource<ReportedPieces>().pieces.insert(door.piece).second) {
                std::cerr << "error: hidden_doors: the piece `" << piece_entity_name(door.piece) << "` of door `"
                          << door.piece << "` is not a cuboid body; the door is skipped (use a box piece)\n";
            }
            continue;
        }
        const auto made = world.spawn_named(door_entity_name(door.piece));
        if (!made) {
            std::cerr << "error: hidden_doors: cannot spawn `" << door_entity_name(door.piece)
                      << "`: " << made.error().message << '\n';
            continue;
        }
        world.add<HiddenDoorState>(*made, HiddenDoorState{.piece = door.piece, .open = false});
        world.add<api::NetPose>(*made, api::NetPose{.translation = box->first.translation});
        world.add<api::Transform>(*made, api::Transform{.translation = box->first.translation});
        world.add<api::NetZoneWide>(*made);
    }
}

// A reset dungeon (DungeonReset) closes its doors again (where the game is decided).
void close_reset_doors(api::World& world) {
    const auto resets = gameplay_api::read_messages<gameplay_api::DungeonReset>(world);
    if (resets.empty() || !gameplay_api::is_authority(world)) {
        return;
    }
    const gameplay_api::MapAreas areas = world.resource<gameplay_api::MapAreas>();
    for (const auto& [piece, entry] : doors_here(world)) {
        if (!entry.second.open) {
            continue;
        }
        const auto* pose = world.try_get<const api::NetPose>(entry.first);
        constexpr float far = std::numeric_limits<float>::max();
        const Vec3 at = pose != nullptr ? pose->translation : Vec3{far, far, far};
        const gameplay_api::Area* area = areas.at(at);
        if (area != nullptr && std::ranges::any_of(resets, [&](const gameplay_api::DungeonReset& reset) {
                return reset.area == area->id;
            })) {
            close_door(world, entry.first);
        }
    }
}

// Every machine: an open door's roll counts up to its end.
void advance_rolls(api::World& world) {
    for (const auto& [piece, entry] : doors_here(world)) {
        HiddenDoorState state = entry.second;
        if (!state.open) {
            continue;
        }
        const HiddenDoor* door = world.resource<HiddenDoorsConfig>().door(state.piece);
        if (door == nullptr) {
            continue;
        }
        if (state.roll_ticks < roll_ticks_total(world, *door)) {
            ++state.roll_ticks;
            world.add<HiddenDoorState>(entry.first, std::move(state));
        }
    }
}

// Every machine: the piece of an open door is Intangible, of a closed one solid. Pieces of doors this machine has no
// entity for are left as they are (the server's value arrives with the piece's own state).
void sync_piece_tangibility(api::World& world) {
    for (const auto& [piece, entry] : doors_here(world)) {
        const auto entity = piece_entity(world, piece);
        if (!entity) {
            continue;
        }
        const bool intangible = world.has<api::Intangible>(*entity);
        if (entry.second.open && !intangible) {
            world.add<api::Intangible>(*entity);
        } else if (!entry.second.open && intangible) {
            world.remove<api::Intangible>(*entity);
        }
    }
}

}  // namespace retreat::modules_hidden_doors
