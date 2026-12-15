// Creating and removing characters.
#include "retreat_module_player_spawn/spawn.hpp"

#include <algorithm>
#include <format>
#include <iostream>

#include "internal.hpp"
#include "retreat_engine_api/character_visual.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/spawn_choice.hpp"
#include "retreat_module_player_spawn/config.hpp"

namespace retreat::modules_player_spawn {
namespace {

namespace api = engine_api;
using gameplay_api::PlayerId;
using gameplay_api::Vec3;

}  // namespace

void warn(std::string_view message) {
    std::cerr << "warning: " << message << '\n';
}

std::vector<Vec3> occupied_feet(api::World& world) {
    const auto size = world.resource<const gameplay_api::CharacterSize>();
    std::vector<Vec3> feet;
    world.for_each_named_in_name_order<const PlayerId, const api::Transform>(
        [&](api::Entity, const PlayerId&, const api::Transform& transform) {
            feet.push_back(size.feet(transform.translation));
        });
    return feet;
}

std::expected<api::Entity, PlayerSpawnError> spawn_character_named(api::World& world, PlayerId player,
                                                                   gameplay_api::SpawnPoint spawn,
                                                                   const std::string& name) {
    const auto size = world.resource<const gameplay_api::CharacterSize>();
    // A character that left keeps its name for the engine's rollback window.
    const PlayerSpawnError taken{.code = SpawnErrorCode::NameTaken,
                                 .message = std::format("an entity named `{}` already exists", name)};
    if (!world.ensure_name_is_free(name)) {
        return std::unexpected(taken);
    }
    std::size_t players = 0;
    world.for_each_named_in_name_order<const PlayerId>([&](api::Entity, const PlayerId&) { ++players; });
    const auto* config = world.try_resource<PlayerSpawnConfig>();
    const std::size_t max_bodies = config != nullptr ? config->max_bodies : gameplay_api::max_players;
    if (players >= max_bodies) {
        return std::unexpected(PlayerSpawnError{
            .code = SpawnErrorCode::Full,
            .message = std::format("there are already {} players (`PlayerSpawnConfig::max_bodies`)", max_bodies)});
    }
    const auto body = world.spawn_named(name);
    if (!body) {
        return std::unexpected(taken);
    }
    world.add<PlayerId>(*body, player);
    world.add<gameplay_api::LookAngles>(*body, gameplay_api::LookAngles{.yaw = spawn.yaw, .pitch = 0.0F});
    world.add<api::PhysicsBody>(*body, api::PhysicsBody::character(size.capsule_half_height(), size.radius));
    world.add<api::Transform>(*body, api::Transform{.translation = size.center(spawn.feet)});
    // The engine draws a plain capsule for a character without a model (a visual module replaces it).
    world.add<api::CharacterVisual>(*body);
    world.add<api::EntityColor>(*body, api::EntityColor{.color = {0.9F, 0.35F, 0.25F}});
    return *body;
}

std::expected<void, PlayerSpawnError> spawn_character(api::World& world, PlayerId player) {
    const std::vector<Vec3> occupied = occupied_feet(world);
    const auto& points = world.resource<const gameplay_api::SpawnPoints>().points;
    const auto index = gameplay_api::choose_spawn_point(points, occupied);
    if (!index) {
        return std::unexpected(PlayerSpawnError{.code = SpawnErrorCode::NoSpawnPoint,
                                                .message = "there are no spawn points; load a map first"});
    }
    const gameplay_api::SpawnPoint spawn = points[*index];
    const auto body = spawn_character_named(world, player, spawn, gameplay_api::player_entity_name(player));
    if (!body) {
        return std::unexpected(body.error());
    }
    return {};
}

void spawn_joined_clients(api::World& world) {
    std::vector<std::uint32_t> joined;
    for (const auto& message : world.resource<api::TickMessages<api::NetClientJoined>>().read()) {
        joined.push_back(message.client_id);
    }
    std::ranges::sort(joined);
    for (const std::uint32_t client_id : joined) {
        if (const auto spawned = spawn_character(world, PlayerId{.value = client_id}); !spawned) {
            warn(std::format("player_spawn: client {} gets no character: {}", client_id, spawned.error().message));
        }
    }
}

void remove_left_clients(api::World& world) {
    for (const auto& message : world.resource<api::TickMessages<api::NetClientLeft>>().read()) {
        world.for_each_named_in_name_order<const PlayerId>([&](api::Entity entity, const PlayerId& player) {
            if (player.value == message.client_id) {
                // Retired, not despawned: a client may still rewind past this tick.
                world.add<api::RemovePhysicsBody>(entity);
            }
        });
    }
}

}  // namespace retreat::modules_player_spawn
