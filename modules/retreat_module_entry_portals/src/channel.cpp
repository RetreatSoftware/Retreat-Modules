// The timed interaction of the entry portals ("channel", `docs/World_Interactions_Reference.md` in Dungeon-Crawler):
// pressing F (or the panel's button) in a city portal or in a dungeon entrance starts a contract Channel on the body;
// the trip happens only when it completes.
//
// - Starting checks the same rules the old instant trip checked (level, place, way out open).
// - Completing checks again what can change meanwhile (still in the portal, level) but not the way out: a leave channel
//   started while WayOut lasted completes even if WayOut ends first.
// - Interruptions (channel_interruption: died, hit, attacked, moved) and pressing again cancel it with no effect and a
//   ChannelNotice.
// - Zero seconds in the config means no channel: the trip happens at the press.
// - Only where the game is decided does a channel complete or cancel; every machine counts the bar down.
#include <algorithm>
#include <limits>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_entry_portals/module.hpp"

namespace retreat::modules_entry_portals {

namespace {

namespace api = engine_api;
using gameplay_api::Channel;
using gameplay_api::ChannelAction;

// Whether `action` belongs to this module.
[[nodiscard]] bool is_entry_action(ChannelAction action) {
    return action == ChannelAction::EnterDungeon || action == ChannelAction::LeaveEntrance;
}

void set_notice(api::World& world, api::Entity body, std::string_view text) {
    world.add<gameplay_api::ChannelNotice>(
        body, gameplay_api::next_channel_notice(world.try_get<const gameplay_api::ChannelNotice>(body), text));
}

[[nodiscard]] bool contains(const std::vector<api::Entity>& list, api::Entity entity) {
    return std::ranges::find(list, entity) != list.end();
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

std::uint32_t channel_ticks(api::World& world, ChannelAction action) {
    const auto& config = world.resource<const EntryPortalsConfig>();
    float seconds = 0.0F;
    if (action == ChannelAction::EnterDungeon) {
        seconds = config.enter_seconds;
    } else if (action == ChannelAction::LeaveEntrance) {
        seconds = config.leave_seconds;
    }
    return gameplay_api::ticks_from_seconds(seconds, world.resource<const api::FixedTime>().timestep_ns());
}

std::optional<Channel> current_channel(api::World& world, api::Entity body) {
    const auto* channel = world.try_get<const Channel>(body);
    if (channel == nullptr || !is_entry_action(channel->action)) {
        return std::nullopt;
    }
    return *channel;
}

void begin_channel(api::World& world, api::Entity body, ChannelAction action, std::uint32_t ticks,
                   gameplay_api::Vec3 feet) {
    world.add<Channel>(body, Channel::start(action, ticks, feet));
}

void cancel_channel(api::World& world, api::Entity body, std::string_view text) {
    world.remove<Channel>(body);
    set_notice(world, body, text);
}

// Every machine counts down; where the game is decided, each channel of this module is interrupted, completed or just
// counted down.
void run_channels(api::World& world) {
    const bool authority = gameplay_api::is_authority(world);
    std::vector<std::pair<api::Entity, Channel>> channels;
    // Retired bodies only, as in Rust (`Without<RetiredEntity>`): a body marked `RemoveNetEntity` still completes its
    // trip. extraction_portals also skips those, as its Rust code does; the two crates differ, the port keeps both.
    world.for_each_named_in_name_order<const Channel>([&](api::Entity entity, const Channel& channel) {
        if (!world.has<api::RetiredEntity>(entity) && is_entry_action(channel.action)) {
            channels.emplace_back(entity, channel);
        }
    });
    const auto events = world.resource<const ChannelEvents>();
    const float tolerance = world.resource<const EntryPortalsConfig>().cancel_move_metres;
    const auto size = world.resource<const gameplay_api::CharacterSize>();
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
        const auto* transform = world.try_get<const api::Transform>(body);
        constexpr float far = std::numeric_limits<float>::max();
        const auto feet = transform != nullptr ? size.feet(transform->translation) : gameplay_api::Vec3{far, far, far};
        if (const auto reason =
                gameplay_api::channel_interruption(channel.start_xz(), feet, tolerance, alive,
                                                   contains(events.hurt, body), contains(events.attackers, body))) {
            cancel_channel(world, body, gameplay_api::channel_interruption_notice(*reason));
        } else if (channel.ticks_left <= 1) {
            world.remove<Channel>(body);
            complete_channel(world, body, channel.action);
        } else {
            --channel.ticks_left;
            world.add<Channel>(body, channel);
        }
    }
}

}  // namespace retreat::modules_entry_portals
