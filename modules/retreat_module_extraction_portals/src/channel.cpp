// Extracting by channel (`docs/World_Interactions_Reference.md` in Dungeon-Crawler): standing in an open portal's reach
// and pressing F (or the panel's button) starts a contract Channel; the trip to the city happens only when it
// completes.
//
// - Starting needs a living character within an open portal's reach (otherwise nothing happens: no notice, because the
//   entry portals' F shares the key).
// - Pressing again cancels. Dying, being hit, attacking, moving (channel_interruption) or the portal closing or going
//   out of reach cancel it with a ChannelNotice, and no effect.
// - ExtractionPortalsConfig::channel_seconds 0 means no channel: the trip happens at the press.
// - Only where the game is decided does a channel complete or cancel; every machine counts the bar down.
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/time.hpp"

namespace retreat::modules_extraction_portals {

namespace {

namespace api = engine_api;
using gameplay_api::Channel;
using gameplay_api::ChannelAction;
using gameplay_api::Vec3;

[[nodiscard]] bool contains(const std::vector<api::Entity>& list, api::Entity entity) {
    return std::ranges::find(list, entity) != list.end();
}

// Whether `feet` are within the reach of some open portal.
[[nodiscard]] bool in_reach(api::World& world, Vec3 feet) {
    return std::ranges::any_of(open_portals(world), [&](const OpenPortal& open) {
        const float dx = open.at.x - feet.x;
        const float dz = open.at.z - feet.z;
        return std::sqrt(dx * dx + dz * dz) <= open.portal.reach;
    });
}

[[nodiscard]] Vec3 feet_of(api::World& world, api::Entity body) {
    constexpr float far = std::numeric_limits<float>::max();
    const auto* transform = world.try_get<const api::Transform>(body);
    const Vec3 center = transform != nullptr ? transform->translation : Vec3{far, far, far};
    return world.resource<const gameplay_api::CharacterSize>().feet(center);
}

void cancel(api::World& world, api::Entity body, std::string_view text) {
    world.remove<Channel>(body);
    world.add<gameplay_api::ChannelNotice>(
        body, gameplay_api::next_channel_notice(world.try_get<const gameplay_api::ChannelNotice>(body), text));
}

// The trip to the city: the effect of a completed channel.
void apply_extraction(api::World& world, api::Entity body) {
    const auto place = gameplay_api::city_arrival(world, body);
    if (!place) {
        std::cerr << "extraction_portals: the map has no home area spawn point to return to\n";
        return;
    }
    gameplay_api::send_character_to(world, body, *place);
    count_extraction(world, body, place->feet);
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

// `extraction.use` (key F): a player request. Cancels a channel in progress; else, in an open portal's reach, starts
// one (or extracts at once when the channel takes 0 seconds).
api::CommandResult use_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    if (!gameplay_api::route_request(world, "extraction.use")) {
        return api::CommandOutcome::proceed();
    }
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto playing = gameplay_api::playing_body(world, *player);
    if (!playing) {
        return gameplay_api::refused(world, args, "you are not playing a character");
    }
    const api::Entity body = playing->entity;
    if (const auto* health = world.try_get<const gameplay_api::Health>(body);
        health != nullptr && !health->is_alive()) {
        return api::CommandOutcome::proceed();
    }
    if (const auto* channel = world.try_get<const Channel>(body);
        channel != nullptr && channel->action == ChannelAction::Extract) {
        cancel(world, body, "Cancelled");
        return api::CommandOutcome::proceed();
    }
    const Vec3 feet = feet_of(world, body);
    if (!in_reach(world, feet)) {
        return api::CommandOutcome::proceed();
    }
    const auto ticks = gameplay_api::ticks_from_seconds(world.resource<const ExtractionPortalsConfig>().channel_seconds,
                                                        world.resource<const api::FixedTime>().timestep_ns());
    if (ticks == 0) {
        apply_extraction(world, body);
    } else {
        world.add<Channel>(body, Channel::start(ChannelAction::Extract, ticks, feet));
    }
    return api::CommandOutcome::proceed();
}

// Every machine counts down; where the game is decided, each extraction channel is interrupted, completed or just
// counted down.
void run_channels(api::World& world) {
    const bool authority = gameplay_api::is_authority(world);
    std::vector<std::pair<api::Entity, Channel>> channels;
    world.for_each_named_in_name_order<const gameplay_api::PlayerId, const Channel>(
        [&](api::Entity entity, const gameplay_api::PlayerId&, const Channel& channel) {
            if (!world.has<api::RetiredEntity>(entity) && !world.has<api::RemoveNetEntity>(entity) &&
                channel.action == ChannelAction::Extract) {
                channels.emplace_back(entity, channel);
            }
        });
    const auto events = world.resource<const ChannelEvents>();
    const float tolerance = world.resource<const ExtractionPortalsConfig>().cancel_move_metres;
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
        if (const auto reason =
                gameplay_api::channel_interruption(channel.start_xz(), feet, tolerance, alive,
                                                   contains(events.hurt, body), contains(events.attackers, body))) {
            cancel(world, body, gameplay_api::channel_interruption_notice(*reason));
        } else if (!in_reach(world, feet)) {
            cancel(world, body, "Cancelled: the portal closed");
        } else if (channel.ticks_left <= 1) {
            world.remove<Channel>(body);
            apply_extraction(world, body);
        } else {
            --channel.ticks_left;
            world.add<Channel>(body, channel);
        }
    }
}

}  // namespace retreat::modules_extraction_portals
