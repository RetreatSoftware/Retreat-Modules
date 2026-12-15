// `areas.*` commands.
#include <charconv>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_gameplay_api/spawn_choice.hpp"

namespace retreat::modules_areas {

namespace {

namespace api = engine_api;
using api::CommandArgs;
using api::CommandResult;
using api::World;

[[nodiscard]] std::string known_areas(const gameplay_api::MapAreas& areas) {
    if (areas.areas.empty()) {
        return "none (the map has no areas)";
    }
    std::string text;
    for (const auto& area : areas.areas) {
        text += (text.empty() ? "" : ", ") + area.id.value;
    }
    return text;
}

// The character of `who`: a player id, `me` (this machine's player) or a body's entity name.
[[nodiscard]] std::expected<std::optional<api::Entity>, api::CommandError> character_named(World& world,
                                                                                           const CommandArgs& args,
                                                                                           const std::string& who) {
    if (who == "me") {
        const auto player = gameplay_api::local_player_id(world.resource<const api::NetLocalClient>(),
                                                          world.resource<const gameplay_api::SoloPlayer>());
        if (!player) {
            return std::unexpected(args.failure("this machine has no player"));
        }
        return gameplay_api::character_of(world, *player);
    }
    std::uint32_t id = 0;
    const char* const end = who.data() + who.size();
    const auto parsed = std::from_chars(who.data(), end, id);
    if (parsed.ec == std::errc{} && parsed.ptr == end) {
        return gameplay_api::character_of(world, gameplay_api::PlayerId{.value = id});
    }
    return gameplay_api::named_entity(world, who);
}

}  // namespace

// `areas.travel_test <area>`: a player request (test travel); moves the sender's character.
CommandResult travel_test_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto target = args.parse<std::string>(0, "area");
    if (!target) {
        return std::unexpected(target.error());
    }
    if (!gameplay_api::route_request(world, "areas.travel_test " + *target)) {
        return api::CommandOutcome::proceed();
    }
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const CommandArgs moved("areas.move", "areas.move <player> <area>", {std::to_string(player->value), *target});
    return move_command(world, moved);
}

// `areas.move <player> <area>`: puts the player's character at a spawn point of the area.
CommandResult move_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto id = args.parse<std::uint32_t>(0, "player");
    if (!id) {
        return std::unexpected(id.error());
    }
    const auto target = args.parse<std::string>(1, "area");
    if (!target) {
        return std::unexpected(target.error());
    }
    const gameplay_api::PlayerId player{.value = *id};
    const auto& areas = world.resource<const gameplay_api::MapAreas>();
    const auto* area = areas.get(*target);
    if (area == nullptr) {
        return std::unexpected(args.failure("no area `" + *target + "`; areas: " + known_areas(areas)));
    }
    const auto character = gameplay_api::character_of(world, player);
    if (!character) {
        return std::unexpected(args.failure("player " + std::to_string(player.value) + " has no character"));
    }
    const auto points =
        gameplay_api::MapAreas::spawn_points_in(world.resource<const gameplay_api::SpawnPoints>().points, *area);
    const auto size = world.resource<const gameplay_api::CharacterSize>();
    std::vector<gameplay_api::Vec3> occupied;
    world.for_each_named_in_name_order<gameplay_api::PlayerId, api::Transform>(
        [&](api::Entity entity, gameplay_api::PlayerId&, api::Transform& transform) {
            if (entity != *character) {
                occupied.push_back(size.feet(transform.translation));
            }
        });
    const auto index = gameplay_api::choose_spawn_point(points, occupied);
    if (!index) {
        return std::unexpected(
            args.failure("area `" + *target + "` has no spawn point to arrive at; add one to the map"));
    }
    const auto arrival = points[*index];
    world.add<api::PhysicsTeleport>(*character, api::PhysicsTeleport{.position = size.center(arrival.feet)});
    world.add<gameplay_api::InArea>(*character, gameplay_api::InArea{.area = area->id});
    if (auto* look = world.try_get<gameplay_api::LookAngles>(*character); look != nullptr) {
        look->yaw = arrival.yaw;
    }
    return api::CommandOutcome::proceed();
}

// `areas.list`: logs every area and its rules.
CommandResult list_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    const auto& areas = world.resource<const gameplay_api::MapAreas>();
    if (areas.areas.empty()) {
        std::cerr << "areas: none (the map has no areas)\n";
    }
    for (const auto& area : areas.areas) {
        const auto flag = [](bool value) { return value ? "true" : "false"; };
        std::cerr << "area `" << area.id.value << "` \"" << area.name << "\": safe " << flag(area.rules.safe)
                  << ", pvp " << flag(area.rules.pvp) << ", tier " << area.rules.tier << ", max entry level "
                  << (area.rules.max_entry_level ? std::to_string(*area.rules.max_entry_level) : "none") << ", x "
                  << api::display_number(area.min.x) << ".." << api::display_number(area.max.x) << ", z "
                  << api::display_number(area.min.y) << ".." << api::display_number(area.max.y)
                  << (area.home ? ", home" : "") << '\n';
    }
    return api::CommandOutcome::proceed();
}

// `assert.area <who> <area>`: `who` is a player id, `me` (this machine's player) or a body's entity name (a server
// script names bodies, it knows no client's player id).
CommandResult assert_area_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto who = args.parse<std::string>(0, "player id, me or body name");
    if (!who) {
        return std::unexpected(who.error());
    }
    const auto expected = args.parse<std::string>(1, "area");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto character = character_named(world, args, *who);
    if (!character) {
        return std::unexpected(character.error());
    }
    if (!character->has_value()) {
        return std::unexpected(args.failure("`" + *who + "` has no character"));
    }
    const auto* in_area = world.try_get<const gameplay_api::InArea>(**character);
    if (in_area == nullptr) {
        return std::unexpected(args.failure("`" + *who + "` is in no area yet"));
    }
    if (in_area->area.value != *expected) {
        return std::unexpected(
            args.failure("`" + *who + "` is in area `" + in_area->area.value + "`, expected `" + *expected + "`"));
    }
    return api::CommandOutcome::proceed();
}

}  // namespace retreat::modules_areas
