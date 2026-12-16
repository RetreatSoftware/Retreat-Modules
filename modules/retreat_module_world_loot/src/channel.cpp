// Looting by channel (the user's rule 2026-12-02: every world interactable outside a safe zone): pressing F
// (`loot.use`) or the panel's button next to a pile starts a contract Channel; the window opens only when it completes.
//
// - Seconds by what the pile is (WorldLootConfig): a chest, a drop, a corpse.
// - Pressing again, dying, a hit, an attack, moving, or the pile going, leaving reach or being taken by someone else
//   cancels it with a ChannelNotice and no effect.
// - Only where the game is decided does a channel complete or cancel; every machine counts the bar down.
#include <algorithm>
#include <limits>
#include <utility>

#include "internal.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/interaction.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/time.hpp"

namespace retreat::modules_world_loot {

namespace {

namespace api = engine_api;
using gameplay_api::Channel;
using gameplay_api::ChannelAction;

[[nodiscard]] bool contains(const std::vector<api::Entity>& list, api::Entity entity) {
    return std::ranges::find(list, entity) != list.end();
}

}  // namespace

Vec3 feet_of(api::World& world, api::Entity body) {
    constexpr float far = std::numeric_limits<float>::max();
    const auto* transform = world.try_get<const api::Transform>(body);
    if (transform == nullptr) {
        return {far, far, far};
    }
    return world.resource<gameplay_api::CharacterSize>().feet(transform->translation);
}

std::uint32_t channel_ticks(api::World& world, api::Entity pile) {
    const auto* pose = world.try_get<const api::NetPose>(pile);
    const Vec3 at = pose != nullptr ? pose->translation : Vec3{};
    const auto* area = world.resource<gameplay_api::MapAreas>().at(at);
    if (area != nullptr && area->rules.safe) {
        return 0;
    }
    const WorldLootConfig config = world.resource<WorldLootConfig>();
    float seconds = 0.0F;
    if (const auto* shown = world.try_get<const gameplay_api::LootPile>(pile)) {
        switch (shown->look) {
            case gameplay_api::LootLook::Chest:
                seconds = config.chest_seconds;
                break;
            case gameplay_api::LootLook::Drop:
                seconds = config.drop_seconds;
                break;
            case gameplay_api::LootLook::Corpse:
                seconds = config.corpse_seconds;
                break;
        }
    }
    return gameplay_api::ticks_from_seconds(seconds, world.resource<api::FixedTime>().timestep_ns());
}

void cancel_channel(api::World& world, api::Entity body, std::string_view text) {
    world.remove<Channel>(body);
    world.add<gameplay_api::ChannelNotice>(
        body, gameplay_api::next_channel_notice(world.try_get<const gameplay_api::ChannelNotice>(body), text));
}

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

// Every machine counts down; where the game is decided, each loot channel is interrupted, completed or just counted
// down. Bodies go in name order, so of two channels that end in one tick on one pile the same one wins everywhere.
void run_channels(api::World& world) {
    const bool authority = gameplay_api::is_authority(world);
    std::vector<std::pair<api::Entity, Channel>> channels;
    world.for_each_named_in_name_order<const gameplay_api::PlayerId, const Channel>(
        [&](api::Entity entity, const gameplay_api::PlayerId&, const Channel& channel) {
            if (world.has<gameplay_api::PlayingCharacter>(entity) && !world.has<api::RetiredEntity>(entity) &&
                !world.has<api::RemoveNetEntity>(entity) && channel.action == ChannelAction::OpenLoot) {
                channels.emplace_back(entity, channel);
            }
        });
    if (channels.empty()) {
        return;
    }
    const ChannelEvents events = world.resource<ChannelEvents>();
    const float tolerance = world.resource<WorldLootConfig>().cancel_move_metres;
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
        const auto pile = pile_in_reach(world, body);
        const auto* shown = pile ? world.try_get<const gameplay_api::LootPile>(*pile) : nullptr;
        if (const auto reason =
                gameplay_api::channel_interruption(channel.start_xz(), feet, tolerance, alive,
                                                   contains(events.hurt, body), contains(events.attackers, body))) {
            cancel_channel(world, body, gameplay_api::channel_interruption_notice(*reason));
        } else if (!pile) {
            cancel_channel(world, body, "Cancelled: it is gone");
        } else if (shown != nullptr && shown->opened_by.has_value()) {
            cancel_channel(world, body, "Cancelled: taken by someone");
        } else if (channel.ticks_left <= 1) {
            world.remove<Channel>(body);
            open_now(world, body, *pile);
        } else {
            --channel.ticks_left;
            world.add<Channel>(body, channel);
        }
    }
}

}  // namespace retreat::modules_world_loot
