#include "retreat_module_pvp_rules/module.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net_interest.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_gameplay_api/time.hpp"

namespace retreat::modules_pvp_rules {

namespace {

using engine_api::CommandArgs;
using engine_api::CommandOutcome;
using engine_api::CommandResult;
using gameplay_api::MarkerKind;

[[nodiscard]] bool is_live_mark(engine_api::World& world, engine_api::Entity entity) {
    return !world.has<engine_api::RetiredEntity>(entity) && !world.has<engine_api::RemoveNetEntity>(entity);
}

void reveal_killers(engine_api::World& world) {
    const auto died = gameplay_api::read_messages<gameplay_api::CombatantDied>(world);
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    const PvpRulesConfig config = world.resource<const PvpRulesConfig>();
    const engine_api::DurationNs timestep = world.resource<const engine_api::FixedTime>().timestep_ns();
    const gameplay_api::CharacterSize size = world.resource<const gameplay_api::CharacterSize>();
    for (const gameplay_api::CombatantDied& death : died) {
        if (!death.killer.has_value() || *death.killer == death.victim) {
            continue;
        }
        const engine_api::Entity killer = *death.killer;
        const auto* killer_faction = world.try_get<const gameplay_api::CombatFaction>(killer);
        if (!reveals_killer(death.faction, killer_faction != nullptr ? std::optional(*killer_faction) : std::nullopt)) {
            continue;
        }
        const auto* transform = world.try_get<const engine_api::Transform>(killer);
        if (transform == nullptr) {
            continue;
        }
        const gameplay_api::Vec3 at = size.feet(transform->translation);
        const std::uint64_t number = ++world.resource<RevealCount>().count;
        const auto mark = world.spawn_named(std::format("reveal_{}", number));
        if (!mark) {
            continue;
        }
        world.add<engine_api::NetPose>(*mark, engine_api::NetPose{.translation = at});
        world.add<engine_api::Transform>(*mark, engine_api::Transform{.translation = at});
        world.add<engine_api::NetZoneWide>(*mark);
        world.add<gameplay_api::MapMarker>(*mark, gameplay_api::MapMarker{.kind = MarkerKind::KillReveal});
        world.add<KillReveal>(
            *mark, KillReveal{.killer = killer,
                              .ticks_left = std::max(1U, gameplay_api::ticks_from_seconds(config.reveal_seconds,
                                                                                          timestep))});
    }
}

void follow_and_age_reveals(engine_api::World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    const bool follow = world.resource<const PvpRulesConfig>().follow_killer;
    const gameplay_api::CharacterSize size = world.resource<const gameplay_api::CharacterSize>();
    world.for_each_named_in_name_order<KillReveal>([&](engine_api::Entity entity, KillReveal& reveal) {
        if (!is_live_mark(world, entity)) {
            return;
        }
        if (reveal.ticks_left <= 1) {
            world.add<engine_api::RemoveNetEntity>(entity);
            return;
        }
        --reveal.ticks_left;
        if (!follow || world.has<engine_api::RetiredEntity>(reveal.killer)) {
            return;
        }
        const auto* transform = world.try_get<const engine_api::Transform>(reveal.killer);
        if (transform == nullptr) {
            return;
        }
        const gameplay_api::Vec3 at = size.feet(transform->translation);
        const auto* pose = world.try_get<const engine_api::NetPose>(entity);
        if (pose == nullptr || !(pose->translation == at)) {
            world.add<engine_api::NetPose>(entity, engine_api::NetPose{.translation = at});
        }
    });
}

void remember_seen_reveals(engine_api::World& world) {
    auto& seen = world.resource<SeenKillReveals>().names;
    world.for_each_named_in_name_order<const gameplay_api::MapMarker>(
        [&](engine_api::Entity entity, const gameplay_api::MapMarker& marker) {
            if (marker.kind == MarkerKind::KillReveal && is_live_mark(world, entity)) {
                seen.emplace(*world.name_of(entity));
            }
        });
}

CommandResult assert_seen_command(engine_api::World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::size_t>(0, "count");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const std::size_t seen = world.resource<const SeenKillReveals>().names.size();
    if (seen != *expected) {
        return std::unexpected(
            args.failure(std::format("{} different kill reveals were seen so far, expected {}", seen, *expected)));
    }
    return CommandOutcome::proceed();
}

CommandResult assert_reveals_command(engine_api::World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::size_t>(0, "count");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    std::size_t found = 0;
    world.for_each_unordered<const gameplay_api::MapMarker>(
        [&](engine_api::Entity entity, const gameplay_api::MapMarker& marker) {
            if (marker.kind == MarkerKind::KillReveal && is_live_mark(world, entity)) {
                ++found;
            }
        });
    if (found != *expected) {
        return std::unexpected(args.failure(std::format("{} kill reveals are seen, expected {}", found, *expected)));
    }
    return CommandOutcome::proceed();
}

}  // namespace

std::expected<void, std::string> PvpRulesConfig::validate() const {
    if (!(std::isfinite(reveal_seconds) && reveal_seconds > 0.0F)) {
        return std::unexpected("reveal_seconds must be more than 0");
    }
    return {};
}

bool reveals_killer(gameplay_api::CombatFaction victim, std::optional<gameplay_api::CombatFaction> killer) {
    using Kind = gameplay_api::CombatFaction::Kind;
    return victim.kind == Kind::Player && killer.has_value() && killer->kind == Kind::Player;
}

void install_pvp_rules(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    engine_api::World& world = app.world();
    if (const auto valid = world.init_resource<PvpRulesConfig>().validate(); !valid) {
        throw engine_api::FatalError("invalid PvpRulesConfig: " + valid.error());
    }
    world.init_resource<RevealCount>();
    world.init_resource<SeenKillReveals>();
    engine_api::register_command(app, "assert.kill_reveals", "assert.kill_reveals <count>", &assert_reveals_command);
    engine_api::register_command(app, "assert.kill_reveals_seen", "assert.kill_reveals_seen <count>",
                                 &assert_seen_command);
    // In the tick too: a loaded real-time server runs several ticks in one frame, so a script line in the tick after
    // the kill ran before `Last` had noted the reveal. `Last` stays for reveals that reach a client between ticks.
    app.add_system(engine_api::Schedule::Last, engine_api::system_desc("pvp_rules.remember_seen_last",
                                                                       &remember_seen_reveals));
    const std::string rewards(gameplay_api::gameplay_rewards_set);
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("pvp_rules.reveal_killers", &reveal_killers, {}, {}, {rewards}));
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("pvp_rules.follow_and_age_reveals", &follow_and_age_reveals,
                                           {"pvp_rules.reveal_killers"}, {}, {rewards}));
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("pvp_rules.remember_seen_reveals", &remember_seen_reveals,
                                           {"pvp_rules.follow_and_age_reveals"}, {}, {rewards}));
}

}  // namespace retreat::modules_pvp_rules
