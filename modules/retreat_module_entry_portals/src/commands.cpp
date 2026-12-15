// `portal.enter`, `portal.leave`, `portal.interact` and the assertions.
//
// The three commands are player requests routed to the server. Each starts a channel (see channel.cpp) after the same
// checks the old instant trip made; the trip is apply_enter / apply_leave, run when the channel completes
// (complete_channel), or at once when the channel's configured seconds are 0.
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <variant>

#include "internal.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_entry_portals/module.hpp"

namespace retreat::modules_entry_portals {

namespace {

namespace api = engine_api;
using api::CommandArgs;
using api::CommandResult;
using api::World;
using gameplay_api::ChannelAction;
using gameplay_api::Vec3;

// Shows `text` to the player of `body`.
void notice(World& world, api::Entity body, std::string text) {
    const auto* old = world.try_get<const PortalNotice>(body);
    const std::uint32_t serial = (old != nullptr ? old->serial : 0) + 1;
    world.add<PortalNotice>(body, PortalNotice{.text = std::move(text), .serial = serial});
}

// Why a trip cannot start or complete.
struct Problem {
    // The player's notice (never a command error) when true; else a broken map or setup: a command error naming what
    // to fix.
    bool is_notice = true;
    std::string text;

    [[nodiscard]] static Problem notice_of(std::string text) {
        return {.is_notice = true, .text = std::move(text)};
    }
    [[nodiscard]] static Problem failure_of(std::string text) {
        return {.is_notice = false, .text = std::move(text)};
    }
};

template <class T>
using Checked = std::variant<T, Problem>;

// The feet of `body` (far away without a transform).
[[nodiscard]] Vec3 feet_of(World& world, api::Entity body) {
    constexpr float far = std::numeric_limits<float>::max();
    const auto* transform = world.try_get<const api::Transform>(body);
    const Vec3 center = transform != nullptr ? transform->translation : Vec3{far, far, far};
    return world.resource<const gameplay_api::CharacterSize>().feet(center);
}

// Whether `body` is a living character (no health: alive).
[[nodiscard]] bool is_alive(World& world, api::Entity body) {
    const auto* health = world.try_get<const gameplay_api::Health>(body);
    return health == nullptr || health->is_alive();
}

// The entrance a trip from the city portal under `body` arrives at, or why not.
[[nodiscard]] Checked<gameplay_api::DungeonEntrance> check_enter(World& world, api::Entity body) {
    const Vec3 feet = feet_of(world, body);
    const auto spot = entry_place_near(world, feet);
    if (!spot) {
        return Problem::notice_of("Stand in a portal to enter");
    }
    const auto& areas = world.resource<const gameplay_api::MapAreas>();
    const auto* area = areas.get(spot->dungeon.value);
    if (area == nullptr) {
        return Problem::failure_of("portal `" + spot->name + "` leads to area `" + spot->dungeon.value +
                                   "`, which the map does not have");
    }
    const auto level = gameplay_api::character_level(world, body);
    if (!may_enter(level, area->rules.max_entry_level)) {
        const auto max = area->rules.max_entry_level.value_or(0);
        return Problem::notice_of("Level " + std::to_string(level) + " is too high (at most " + std::to_string(max) +
                                  ")");
    }
    const auto* entrance = world.resource<const gameplay_api::DungeonEntrances>().of_area(areas, area->id);
    if (entrance == nullptr) {
        return Problem::failure_of("area `" + area->id.value +
                                   "` has no entrance to arrive at; add one to the map's `dungeon_entrances`");
    }
    return *entrance;
}

// The city point a trip out through the entrance under `body` arrives at, or why not. `need_way_out`: the way out must
// still be open (checked when starting, not when completing).
[[nodiscard]] Checked<gameplay_api::SpawnPoint> check_leave(World& world, api::Entity body, bool need_way_out) {
    if (need_way_out && !world.has<WayOut>(body)) {
        return Problem::notice_of("The way out is closed");
    }
    if (!entrance_at(world, body)) {
        return Problem::notice_of("Stand in the entrance to leave");
    }
    const auto arrival = gameplay_api::city_arrival(world, body);
    if (!arrival) {
        return Problem::failure_of("the map has no home area spawn point to return to");
    }
    return *arrival;
}

// The trip into the dungeon (the effect of a completed enter channel).
void apply_enter(World& world, api::Entity body, const gameplay_api::DungeonEntrance& entrance) {
    gameplay_api::send_character_to(world, body, {.feet = entrance.feet, .yaw = entrance.yaw});
    const auto config = world.resource<const EntryPortalsConfig>();
    const auto timestep = world.resource<const api::FixedTime>().timestep_ns();
    if (const auto protection = gameplay_api::ticks_from_seconds(config.protection_seconds, timestep); protection > 0) {
        world.add<gameplay_api::Protection>(body, gameplay_api::Protection{.ticks_left = protection});
    }
    if (const auto way_out = gameplay_api::ticks_from_seconds(config.way_out_seconds, timestep); way_out > 0) {
        world.add<WayOut>(body, WayOut{.ticks_left = way_out});
    }
    const auto* old = world.try_get<const PortalNotice>(body);
    if (old != nullptr && !old->text.empty()) {
        notice(world, body, "");
    }
    announce_arrival(world, entrance);
    count_trip(world, body, entrance.feet);
}

// The trip out of the dungeon (the effect of a completed leave channel).
void apply_leave(World& world, api::Entity body, gameplay_api::SpawnPoint place) {
    gameplay_api::send_character_to(world, body, place);
    count_trip(world, body, place.feet);
    world.remove<WayOut>(body);
    world.remove<gameplay_api::Protection>(body);
    notice(world, body, "");
}

void report(World& world, api::Entity body, const Problem& problem) {
    if (problem.is_notice) {
        notice(world, body, problem.text);
    } else {
        std::cerr << "entry_portals: " << problem.text << '\n';
    }
}

// The body of the player who sent `args`, if it is a living character; nullopt after a refusal or when it is dead.
[[nodiscard]] std::expected<std::optional<api::Entity>, api::CommandError> living_body(World& world,
                                                                                       const CommandArgs& args) {
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto playing = gameplay_api::playing_body(world, *player);
    if (!playing) {
        if (const auto refusal = gameplay_api::refused(world, args, "you are not playing a character"); !refusal) {
            return std::unexpected(refusal.error());
        }
        return std::optional<api::Entity>{};
    }
    if (!is_alive(world, playing->entity)) {
        return std::optional<api::Entity>{};
    }
    return std::optional<api::Entity>{playing->entity};
}

// The press of an enter: cancels a channel in progress, else starts one (or enters at once).
CommandResult press_enter(World& world, const CommandArgs& args, api::Entity body) {
    if (current_channel(world, body)) {
        cancel_channel(world, body, "Cancelled");
        return api::CommandOutcome::proceed();
    }
    const auto checked = check_enter(world, body);
    if (const auto* problem = std::get_if<Problem>(&checked)) {
        if (!problem->is_notice) {
            return std::unexpected(args.failure(problem->text));
        }
        notice(world, body, problem->text);
        return api::CommandOutcome::proceed();
    }
    const auto& entrance = std::get<gameplay_api::DungeonEntrance>(checked);
    const auto ticks = channel_ticks(world, ChannelAction::EnterDungeon);
    if (ticks == 0) {
        apply_enter(world, body, entrance);
    } else {
        begin_channel(world, body, ChannelAction::EnterDungeon, ticks, feet_of(world, body));
    }
    return api::CommandOutcome::proceed();
}

// The press of a leave: cancels a channel in progress, else starts one (or leaves at once).
CommandResult press_leave(World& world, const CommandArgs& args, api::Entity body) {
    if (current_channel(world, body)) {
        cancel_channel(world, body, "Cancelled");
        return api::CommandOutcome::proceed();
    }
    const auto checked = check_leave(world, body, true);
    if (const auto* problem = std::get_if<Problem>(&checked)) {
        if (!problem->is_notice) {
            return std::unexpected(args.failure(problem->text));
        }
        notice(world, body, problem->text);
        return api::CommandOutcome::proceed();
    }
    const auto place = std::get<gameplay_api::SpawnPoint>(checked);
    const auto ticks = channel_ticks(world, ChannelAction::LeaveEntrance);
    if (ticks == 0) {
        apply_leave(world, body, place);
    } else {
        begin_channel(world, body, ChannelAction::LeaveEntrance, ticks, feet_of(world, body));
    }
    return api::CommandOutcome::proceed();
}

[[nodiscard]] std::expected<api::Entity, api::CommandError> named_entity_arg(World& world, const CommandArgs& args) {
    const auto name = args.parse<std::string>(0, "entity");
    if (!name) {
        return std::unexpected(name.error());
    }
    const auto entity = gameplay_api::named_entity(world, *name);
    if (!entity) {
        return std::unexpected(args.failure("there is no entity `" + *name + "`"));
    }
    return *entity;
}

}  // namespace

// A channel of this module completed: checks again what can change meanwhile and makes the trip. A problem shows as the
// player's notice (a broken setup is logged).
void complete_channel(World& world, api::Entity body, ChannelAction action) {
    if (action == ChannelAction::EnterDungeon) {
        const auto checked = check_enter(world, body);
        if (const auto* problem = std::get_if<Problem>(&checked)) {
            report(world, body, *problem);
        } else {
            apply_enter(world, body, std::get<gameplay_api::DungeonEntrance>(checked));
        }
    } else if (action == ChannelAction::LeaveEntrance) {
        const auto checked = check_leave(world, body, false);
        if (const auto* problem = std::get_if<Problem>(&checked)) {
            report(world, body, *problem);
        } else {
            apply_leave(world, body, std::get<gameplay_api::SpawnPoint>(checked));
        }
    }
}

// `portal.enter`: a player request (see the module docs).
CommandResult enter_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    if (!gameplay_api::route_request(world, "portal.enter")) {
        return api::CommandOutcome::proceed();
    }
    const auto body = living_body(world, args);
    if (!body) {
        return std::unexpected(body.error());
    }
    return body->has_value() ? press_enter(world, args, **body) : api::CommandOutcome::proceed();
}

// `portal.leave`: a player request: back to the city through the entrance, only for a character that arrived less than
// the way-out time ago and stands in it.
CommandResult leave_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    if (!gameplay_api::route_request(world, "portal.leave")) {
        return api::CommandOutcome::proceed();
    }
    const auto body = living_body(world, args);
    if (!body) {
        return std::unexpected(body.error());
    }
    return body->has_value() ? press_leave(world, args, **body) : api::CommandOutcome::proceed();
}

// `portal.interact` (key F): the one interaction press. Cancels a channel in progress; else in a dungeon entrance it
// leaves, anywhere else it enters (the notice says to stand in a portal).
CommandResult interact_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    if (!gameplay_api::route_request(world, "portal.interact")) {
        return api::CommandOutcome::proceed();
    }
    const auto found = living_body(world, args);
    if (!found) {
        return std::unexpected(found.error());
    }
    if (!found->has_value()) {
        return api::CommandOutcome::proceed();
    }
    const api::Entity body = **found;
    const Vec3 feet = feet_of(world, body);
    const bool in_city_portal = entry_place_near(world, feet).has_value();
    const bool in_entrance = world.resource<const gameplay_api::DungeonEntrances>().near(feet) != nullptr;
    return in_entrance && !in_city_portal ? press_leave(world, args, body) : press_enter(world, args, body);
}

// `assert.protected <entity>`.
CommandResult assert_protected(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto entity = named_entity_arg(world, args);
    if (!entity) {
        return std::unexpected(entity.error());
    }
    if (!world.has<gameplay_api::Protection>(*entity)) {
        return std::unexpected(args.failure("it is not protected"));
    }
    return api::CommandOutcome::proceed();
}

// `assert.unprotected <entity>`.
CommandResult assert_unprotected(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto entity = named_entity_arg(world, args);
    if (!entity) {
        return std::unexpected(entity.error());
    }
    if (const auto* protection = world.try_get<const gameplay_api::Protection>(*entity)) {
        return std::unexpected(
            args.failure("it is protected for " + std::to_string(protection->ticks_left) + " more ticks"));
    }
    return api::CommandOutcome::proceed();
}

// `assert.entrance_portals <count>`: this machine sees exactly this many entrance portals.
CommandResult assert_entrance_portals(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::uint32_t>(0, "count");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    std::size_t found = 0;
    world.for_each_unordered<const gameplay_api::MapMarker>(
        [&](api::Entity entity, const gameplay_api::MapMarker& marker) {
            if (marker.kind == gameplay_api::MarkerKind::EntrancePortal && !world.has<api::RetiredEntity>(entity) &&
                !world.has<api::RemoveNetEntity>(entity)) {
                ++found;
            }
        });
    if (found != *expected) {
        return std::unexpected(
            args.failure(std::to_string(found) + " entrance portals are seen, expected " + std::to_string(*expected)));
    }
    return api::CommandOutcome::proceed();
}

// `assert.portal_notice <text...>`: this machine's player's portal notice (empty: none).
CommandResult assert_notice(World& world, const CommandArgs& args) {
    std::string expected;
    for (const auto& word : args.rest(0)) {
        expected += (expected.empty() ? "" : " ") + word;
    }
    const auto player = gameplay_api::local_player_id(world.resource<const api::NetLocalClient>(),
                                                      world.resource<const gameplay_api::SoloPlayer>());
    if (!player) {
        return std::unexpected(args.failure("this machine has no player"));
    }
    const auto playing = gameplay_api::playing_body(world, *player);
    if (!playing) {
        return std::unexpected(args.failure("this machine's player is not playing"));
    }
    const auto* current = world.try_get<const PortalNotice>(playing->entity);
    const std::string text = current != nullptr ? current->text : std::string{};
    if (text != expected) {
        return std::unexpected(args.failure("the portal notice is `" + text + "`, expected `" + expected + "`"));
    }
    return api::CommandOutcome::proceed();
}

// `assert.way_out <entity> <yes|no>`: whether that character may still leave through the entrance.
CommandResult assert_way_out(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto entity = named_entity_arg(world, args);
    if (!entity) {
        return std::unexpected(entity.error());
    }
    const auto wanted = args.parse<std::string>(1, "yes or no");
    if (!wanted) {
        return std::unexpected(wanted.error());
    }
    const bool open = world.has<WayOut>(*entity);
    if (*wanted == "yes" || *wanted == "no") {
        if ((*wanted == "yes") == open) {
            return api::CommandOutcome::proceed();
        }
        return std::unexpected(args.failure(open ? "its way out is still open" : "its way out is closed"));
    }
    return std::unexpected(args.failure("say yes or no, not `" + *wanted + "`"));
}

}  // namespace retreat::modules_entry_portals
