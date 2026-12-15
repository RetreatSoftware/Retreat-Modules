// The melee tests' app: Ada and a rat with a stand-in caster (port of the top of `tests/melee/main.rs`). The engine's
// real casts are checked by the preview scripts and the network test.
#pragma once

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "retreat_combat_kit/testing.hpp"
#include "retreat_coresdk_math/scalar.hpp"
#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/lag_compensation.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/physics_queries.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/attack_timing.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/shown_actions.hpp"
#include "retreat_gameplay_api/stats.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_module_melee/module.hpp"

namespace retreat::modules_melee::testing {

namespace api = engine_api;
using gameplay_api::Vec3;

// Bare hands' 0.6 s is 39 ticks; a swing not chained recovers twice that.
inline constexpr std::uint32_t fists_long_recovery = 78;
// Yaw 0 looks along -Z, where the rat is; yaw pi looks away.
inline constexpr const char* at_rat = "melee.swing 0 0 0";
inline constexpr const char* away = "melee.swing 3.14159 0 0";

struct Seen {
    std::vector<std::pair<api::Entity, std::uint32_t>> hits;
    std::vector<api::Entity> attackers;
};

inline void record(api::World& world) {
    Seen& seen = world.resource<Seen>();
    for (const auto& hit : gameplay_api::read_messages<gameplay_api::HitRequested>(world)) {
        seen.hits.emplace_back(hit.target, hit.amount);
    }
    for (const auto& started : gameplay_api::read_messages<gameplay_api::AttackStarted>(world)) {
        seen.attackers.push_back(started.attacker);
    }
}

// Meets the rat (a ball of radius 0.4) when the arc points within 10 degrees of it and it is in reach.
inline std::vector<api::CastHit> towards_rat(api::World& world, const api::ArcCast& cast, double /*view_tick*/) {
    const auto rat = world.find_by_name("rat");
    if (!rat) {
        return {};
    }
    const Vec3 at = world.get<const api::Transform>(*rat).translation;
    const Vec3 to = at - cast.origin;
    const float distance = coresdk_math::length(to) - 0.4F;
    const float cosine = coresdk_math::dot(cast.forward, to) / coresdk_math::length(to);
    const bool within = std::acos(std::clamp(cosine, -1.0F, 1.0F)) < 10.0F * 3.14159265F / 180.0F;
    if (distance <= cast.reach && within) {
        return {api::CastHit{.entity = *rat, .name = "rat", .distance = distance, .point = at, .normal = {0.0F, 1.0F, 0.0F}}};
    }
    return {};
}

inline gameplay_api::GridItemCatalog catalog() {
    gameplay_api::GridItemCatalog result;
    gameplay_api::ItemBase shield;
    shield.id = "shield";
    shield.name = "Shield";
    shield.size = {2, 2};
    shield.slots = {gameplay_api::EquipSlot::OffHand};
    shield.max_stack = 1;
    shield.shield = true;
    gameplay_api::ItemBase axe;
    axe.id = "axe";
    axe.name = "Axe";
    axe.size = {2, 3};
    axe.slots = {gameplay_api::EquipSlot::MainHand};
    axe.two_handed = true;
    axe.max_stack = 1;
    axe.weapon = gameplay_api::WeaponProfile{.style = gameplay_api::WeaponStyle::TwoHanded,
                                             .damage = 20,
                                             .attack_seconds = 1.0F,
                                             .reach = 2.2F,
                                             .cost = 15};
    result.bases = {shield, axe};
    gameplay_api::ItemRarity common;
    common.id = "common";
    common.name = "Common";
    common.weight = 1;
    result.rarities = {common};
    return result;
}

inline gameplay_api::CharacterId ada_id() {
    return {.value = "ada-1"};
}

class MeleeApp {
public:
    explicit MeleeApp(const MeleeConfig& config = {}) {
        app.insert_resource(config);
        app.insert_resource(catalog());
        app.insert_resource(api::LagCaster{.arc = &towards_rat});
        install_melee(app);
        app.world().init_resource<Seen>();
        app.add_system(api::Schedule::FixedUpdate,
                       api::system_desc("test.record", &record, {std::string(gameplay_api::gameplay_act_set)}));
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value());
        api::World& world = app.world();
        ada = world.spawn_named("ada").value_or(api::Entity{});
        world.add<gameplay_api::PlayerId>(ada, gameplay_api::PlayerId{.value = 0});
        world.add<gameplay_api::PlayingCharacter>(
            ada, gameplay_api::PlayingCharacter{.id = ada_id(), .name = "Ada", .account = {.value = "ada"}});
        world.add<api::Transform>(ada, api::Transform{.translation = {0.0F, 1.0F, 0.0F}});
        world.add<gameplay_api::Health>(ada, gameplay_api::Health::full(100));
        world.add<gameplay_api::CombatFaction>(ada, gameplay_api::CombatFaction{.kind = gameplay_api::CombatFaction::Kind::Player});
        world.add<gameplay_api::Vitals>(ada, gameplay_api::Vitals::full(30, 0));
        rat = world.spawn_named("rat").value_or(api::Entity{});
        world.add<api::Transform>(rat, api::Transform{.translation = {0.0F, 1.0F, -1.5F}});
        world.add<gameplay_api::Health>(rat, gameplay_api::Health::full(20));
        world.add<gameplay_api::CombatFaction>(rat, gameplay_api::CombatFaction{.kind = gameplay_api::CombatFaction::Kind::Monster});
        tick();
    }

    [[nodiscard]] api::World& world() {
        return app.world();
    }
    void tick(std::uint32_t count = 1) {
        for (std::uint32_t index = 0; index < count; ++index) {
            app.run_fixed_tick();
        }
    }
    [[nodiscard]] std::string error_of(const std::string& line) {
        const auto result = api::run_command_line(world(), line);
        return result ? std::string() : result.error().message;
    }
    void ok(const std::string& line) {
        EXPECT_EQ(error_of(line), "") << line;
    }
    // Runs a line as player 0's input, as the server does, then one tick.
    void send(const std::string& line) {
        world().resource<api::NetCommandSender>().client_id = 0;
        ok(line);
        world().resource<api::NetCommandSender>().client_id.reset();
        tick();
    }
    void equip(std::string_view base, gameplay_api::EquipSlot slot) {
        combat_kit::testing::equip(world(), ada_id(), gameplay_api::PlayerId{.value = 0}, base, slot);
    }
    [[nodiscard]] const std::vector<std::pair<api::Entity, std::uint32_t>>& hits() {
        return world().resource<Seen>().hits;
    }
    // The swing sound ids asked for since the last call.
    [[nodiscard]] std::vector<std::string> heard() {
        std::vector<std::string> ids;
        for (auto& event : world().resource<api::SoundEvents>().requests) {
            ids.push_back(event.id);
        }
        world().resource<api::SoundEvents>().requests.clear();
        return ids;
    }
    void with_hit_time() {
        world().insert_resource(gameplay_api::AttackTiming{.bare_hands = 1.0F / 3.0F});
    }

    api::App app;
    api::Entity ada{};
    api::Entity rat{};
};

}  // namespace retreat::modules_melee::testing
