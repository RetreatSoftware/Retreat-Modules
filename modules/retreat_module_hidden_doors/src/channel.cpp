// Opening by channel (the contract's Channel, like world_loot and extraction_portals): `door.use` (F) next to a closed
// door starts it; the door opens only when it completes.
//
// - Pressing again cancels. Dying, a hit that takes points, an attack, moving (channel_interruption), leaving reach or
//   the door being opened meanwhile cancels it with a ChannelNotice and no effect.
// - F is shared with other modules: with no closed door in reach, or while the body channels another module's action,
//   nothing happens (no error, no notice).
// - Only where the game is decided does a channel complete or cancel; every machine counts the bar down.
#include <algorithm>
#include <limits>

#include "internal.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/interaction.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/time.hpp"

namespace retreat::modules_hidden_doors {

namespace {

namespace api = engine_api;
using gameplay_api::Channel;
using gameplay_api::ChannelAction;

[[nodiscard]] bool contains(const std::vector<api::Entity>& list, api::Entity entity) {
    return std::ranges::find(list, entity) != list.end();
}

[[nodiscard]] Vec3 feet_of(api::World& world, api::Entity body) {
    constexpr float far = std::numeric_limits<float>::max();
    const auto* transform = world.try_get<const api::Transform>(body);
    const Vec3 center = transform != nullptr ? transform->translation : Vec3{far, far, far};
    return world.resource<gameplay_api::CharacterSize>().feet(center);
}

struct DoorInReach {
    api::Entity entity{};
    std::string piece;
};

// The nearest door in reach of `feet` that is open (`open` true) or closed (false) (ties by piece name).
[[nodiscard]] std::optional<DoorInReach> door_in_reach(api::World& world, Vec3 feet, bool open) {
    const HiddenDoorsConfig config = world.resource<HiddenDoorsConfig>();
    std::optional<std::pair<float, DoorInReach>> best;
    for (const auto& [piece, entry] : doors_here(world)) {
        if (entry.second.open != open) {
            continue;
        }
        const HiddenDoor* door = config.door(piece);
        if (door == nullptr) {
            continue;
        }
        const auto found = piece_entity(world, piece);
        const auto box = found ? piece_box(world, *found) : std::nullopt;
        if (!box) {
            continue;
        }
        const auto distance = distance_to_piece(box->first, box->second, feet, door->reach);
        if (!distance || *distance > door->reach) {
            continue;
        }
        if (!best || *distance < best->first) {
            best = std::pair{*distance, DoorInReach{.entity = entry.first, .piece = piece}};
        }
    }
    if (!best) {
        return std::nullopt;
    }
    return best->second;
}

void cancel(api::World& world, api::Entity body, std::string_view text) {
    world.remove<Channel>(body);
    world.add<gameplay_api::ChannelNotice>(
        body, gameplay_api::next_channel_notice(world.try_get<const gameplay_api::ChannelNotice>(body), text));
}

}  // namespace

// Reads this tick's messages (every machine, every tick: messages are not rewound).
void read_events(api::World& world) {
    auto& events = world.resource<ChannelEvents>();
    events.hurt.clear();
    for (const auto& hit : gameplay_api::read_messages<gameplay_api::HitApplied>(world)) {
        if (hit.amount > 0) {
            events.hurt.push_back(hit.target);
        }
    }
    events.attackers.clear();
    for (const auto& attack : gameplay_api::read_messages<gameplay_api::AttackStarted>(world)) {
        events.attackers.push_back(attack.attacker);
    }
}

// `door.use` (key F): a player request. Cancels a door channel in progress; else, next to a closed door, starts one (or
// opens it at once when its channel takes 0 seconds).
api::CommandResult use_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    if (!gameplay_api::route_request(world, "door.use")) {
        return api::CommandOutcome::proceed();
    }
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto found = gameplay_api::character_of(world, *player);
    if (!found) {
        return gameplay_api::refused(world, args, "you have no character");
    }
    const api::Entity body = *found;
    if (const auto* health = world.try_get<const gameplay_api::Health>(body);
        health != nullptr && !health->is_alive()) {
        return api::CommandOutcome::proceed();
    }
    if (const auto* channel = world.try_get<const Channel>(body)) {
        if (channel->action == ChannelAction::OpenDoor) {
            cancel(world, body, "Cancelled");
        }
        // Another module's channel: its own press handles it.
        return api::CommandOutcome::proceed();
    }
    const Vec3 feet = feet_of(world, body);
    const auto door = door_in_reach(world, feet, false);
    if (!door) {
        return api::CommandOutcome::proceed();
    }
    const HiddenDoor* config = world.resource<HiddenDoorsConfig>().door(door->piece);
    const float seconds = config != nullptr ? config->channel_seconds : 0.0F;
    const auto ticks = gameplay_api::ticks_from_seconds(seconds, world.resource<api::FixedTime>().timestep_ns());
    if (ticks == 0) {
        open_door(world, door->entity);
    } else {
        world.add<Channel>(body, Channel::start(ChannelAction::OpenDoor, ticks, feet));
    }
    return api::CommandOutcome::proceed();
}

// Every machine counts down; where the game is decided, each door channel is interrupted, completed or just counted
// down.
void run_channels(api::World& world) {
    const bool authority = gameplay_api::is_authority(world);
    std::vector<std::pair<api::Entity, Channel>> channels;
    world.for_each_named_in_name_order<const gameplay_api::PlayerId, const Channel>(
        [&](api::Entity entity, const gameplay_api::PlayerId&, const Channel& channel) {
            if (!world.has<api::RetiredEntity>(entity) && !world.has<api::RemoveNetEntity>(entity) &&
                channel.action == ChannelAction::OpenDoor) {
                channels.emplace_back(entity, channel);
            }
        });
    if (channels.empty()) {
        return;
    }
    const auto events = world.resource<ChannelEvents>();
    const float tolerance = world.resource<HiddenDoorsConfig>().cancel_move_metres;
    for (auto& [body, channel] : channels) {
        if (!authority) {
            // The server's removal ends it; until then the bar stays full.
            if (channel.ticks_left > 1) {
                --channel.ticks_left;
                world.add<Channel>(body, channel);
            }
            continue;
        }
        const auto* health = world.try_get<const gameplay_api::Health>(body);
        const bool alive = health == nullptr || health->is_alive();
        const Vec3 feet = feet_of(world, body);
        const auto closed = door_in_reach(world, feet, false);
        if (const auto reason =
                gameplay_api::channel_interruption(channel.start_xz(), feet, tolerance, alive,
                                                   contains(events.hurt, body), contains(events.attackers, body))) {
            cancel(world, body, gameplay_api::channel_interruption_notice(*reason));
        } else if (!closed) {
            cancel(world, body, door_in_reach(world, feet, true) ? "Cancelled: it is open" : "Cancelled: out of reach");
        } else if (channel.ticks_left <= 1) {
            world.remove<Channel>(body);
            open_door(world, closed->entity);
        } else {
            --channel.ticks_left;
            world.add<Channel>(body, channel);
        }
    }
}

}  // namespace retreat::modules_hidden_doors
