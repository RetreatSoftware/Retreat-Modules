// Blood with only the engine API and the contract (port of tests/blood/main.rs).
#include <gtest/gtest.h>

#include <string>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_module_blood/module.hpp"

namespace retreat::modules_blood {
namespace {

class BloodApp {
public:
    BloodApp() {
        install_blood(app);
        EXPECT_TRUE(app.finish().has_value());
    }

    engine_api::Entity body(const std::string& name, gameplay_api::CombatFaction faction) {
        const auto entity = app.world().spawn_named(name);
        EXPECT_TRUE(entity.has_value());
        app.world().add<gameplay_api::Health>(*entity, gameplay_api::Health::full(100));
        app.world().add<gameplay_api::CombatFaction>(*entity, faction);
        app.world().add<engine_api::Transform>(*entity, engine_api::Transform{.translation = {1.0F, 1.0F, 0.0F}});
        return *entity;
    }

    void tick() {
        app.run_fixed_tick();
    }

    void hurt(engine_api::Entity entity, std::uint32_t amount) {
        app.world().get<gameplay_api::Health>(entity).apply_damage(amount);
        tick();
    }

    [[nodiscard]] std::uint64_t sprays() {
        return app.world().resource<BloodLog>().sprays;
    }

    [[nodiscard]] std::size_t drops() {
        return app.world().count<BloodDrop>();
    }

    engine_api::App app;
};

// Replaces `players_and_monsters_bleed_on_every_lost_hit_point_and_the_drops_go`.
TEST(Blood, PlayersAndMonstersBleedOnEveryLostHitPointAndTheDropsGo) {
    BloodApp blood;
    const auto player = blood.body("player", gameplay_api::CombatFaction::player());
    const auto monster = blood.body("monster", gameplay_api::CombatFaction::monster());
    blood.tick();
    EXPECT_EQ(blood.sprays(), 0U) << "the first sight is silent";
    blood.hurt(player, 10);
    EXPECT_EQ(blood.sprays(), 1U);
    EXPECT_GT(blood.drops(), 0U);
    // Only named entities are drawn.
    std::size_t named = 0;
    blood.app.world().for_each_named_in_name_order<const BloodDrop>(
        [&named](engine_api::Entity, const BloodDrop&) { ++named; });
    EXPECT_EQ(named, blood.drops());
    blood.hurt(monster, 100);
    EXPECT_EQ(blood.sprays(), 2U) << "the lethal hit bleeds too";
    for (int index = 0; index < 60; ++index) {
        blood.tick();
    }
    EXPECT_EQ(blood.sprays(), 2U);
    EXPECT_EQ(blood.drops(), 0U);
    EXPECT_TRUE(engine_api::run_command_line(blood.app.world(), "assert.blood_sprays 2").has_value());
    EXPECT_FALSE(engine_api::run_command_line(blood.app.world(), "assert.blood_sprays 3").has_value());
}

// Replaces `healing_a_new_maximum_and_replays_do_not_bleed`.
TEST(Blood, HealingANewMaximumAndReplaysDoNotBleed) {
    BloodApp blood;
    const auto player = blood.body("player", gameplay_api::CombatFaction::player());
    blood.tick();
    blood.hurt(player, 0);
    blood.app.world().get<gameplay_api::Health>(player).set_max(50);
    blood.tick();
    blood.app.world().get<gameplay_api::Health>(player).restore();
    blood.tick();
    blood.app.world().resource<engine_api::NetReplaying>().replaying = true;
    blood.hurt(player, 10);
    EXPECT_EQ(blood.sprays(), 0U);
}

// Not in the Rust crate: the drops leave in a fixed pattern, so a run is reproducible.
TEST(Blood, TheDropPatternIsFixedAndSpreadAround) {
    const DropLaunch first = drop_launch(0);
    EXPECT_FLOAT_EQ(first.offset.x, 0.32F);
    EXPECT_FLOAT_EQ(first.offset.y, 0.05F);
    EXPECT_FLOAT_EQ(first.velocity.y, 0.4F);
    EXPECT_EQ(drop_launch(7).velocity, drop_launch(7).velocity);
    EXPECT_EQ(drop_launch(7).offset, drop_launch(7).offset);
}

}  // namespace
}  // namespace retreat::modules_blood
