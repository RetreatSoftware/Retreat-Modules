// Death return with only the engine API and the contract libraries (port of tests/death_return/main.rs).
//
// Rust tests replaced: the_dead_go_back_to_the_city_at_once_and_are_revived,
// monsters_and_unsaved_bodies_stay_where_they_are.
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_module_death_return/module.hpp"

namespace retreat::modules_death_return {
namespace {

using engine_api::Entity;
using gameplay_api::Vec3;

struct Revived {
    std::vector<Entity> targets;
};

void collect(engine_api::World& world) {
    for (const auto& request : gameplay_api::read_messages<gameplay_api::ReviveRequested>(world)) {
        world.resource<Revived>().targets.push_back(request.target);
    }
}

gameplay_api::Area area(const std::string& id, float x, bool safe, bool home) {
    return gameplay_api::Area{.id = {.value = id},
                              .name = id,
                              .rules = {.safe = safe, .pvp = !safe, .tier = safe ? 0U : 1U, .max_entry_level = std::nullopt},
                              .min = {x - 40.0F, -40.0F},
                              .max = {x + 40.0F, 40.0F},
                              .home = home};
}

class DeathApp {
public:
    DeathApp() {
        install_death_return(app);
        app.world().init_resource<Revived>();
        app.add_system(engine_api::Schedule::FixedUpdate,
                       engine_api::system_desc("test.collect", &collect, {}, {},
                                               {std::string(gameplay_api::gameplay_respawned_set)}));
        app.insert_resource(gameplay_api::MapAreas{.areas = {area("city", 0.0F, true, true), area("dungeon", 500.0F, false, false)}});
        app.insert_resource(gameplay_api::SpawnPoints{.points = {{.feet = {0.0F, 0.0F, 8.0F}, .yaw = 0.25F},
                                                                 {.feet = {500.0F, 0.0F, 0.0F}, .yaw = 0.0F}}});
        EXPECT_TRUE(app.finish().has_value());
    }

    void die(Entity victim, gameplay_api::CombatFaction faction) {
        gameplay_api::write_message(app.world(), gameplay_api::CombatantDied{.victim = victim,
                                                                             .faction = faction,
                                                                             .killer = std::nullopt,
                                                                             .position = {500.0F, 0.9F, 0.0F}});
        app.run_fixed_tick();
    }

    engine_api::App app;
};

TEST(DeathReturn, TheDeadGoBackToTheCityAtOnceAndAreRevived) {
    DeathApp game;
    const Entity ada = game.app.world().spawn_named("ada").value_or(Entity{});
    game.app.world().add<gameplay_api::PlayerId>(ada, gameplay_api::PlayerId{.value = 0});
    game.app.world().add<gameplay_api::PlayingCharacter>(
        ada, gameplay_api::PlayingCharacter{.id = {.value = "ada-1"}, .name = "Ada", .account = {.value = "ada"}});
    game.app.world().add<engine_api::Transform>(ada, engine_api::Transform{.translation = {500.0F, 0.9F, 0.0F}});
    game.app.world().add<gameplay_api::InArea>(ada, gameplay_api::InArea{.area = {.value = "dungeon"}});
    game.app.world().add<gameplay_api::LookAngles>(ada);
    game.die(ada, gameplay_api::CombatFaction::player());
    auto& world = game.app.world();
    const auto* teleport = world.try_get<const engine_api::PhysicsTeleport>(ada);
    ASSERT_NE(teleport, nullptr) << "sent home";
    EXPECT_FLOAT_EQ(teleport->position.x, 0.0F);
    EXPECT_FLOAT_EQ(teleport->position.y - 0.9F, 0.0F);
    EXPECT_FLOAT_EQ(teleport->position.z, 8.0F);
    EXPECT_EQ(world.get<gameplay_api::InArea>(ada).area.value, "city");
    EXPECT_FLOAT_EQ(world.get<gameplay_api::LookAngles>(ada).yaw, 0.25F);
    EXPECT_EQ(world.resource<Revived>().targets, std::vector<Entity>{ada});
}

TEST(DeathReturn, MonstersAndUnsavedBodiesStayWhereTheyAre) {
    DeathApp game;
    const Entity rat = game.app.world().spawn_named("rat").value_or(Entity{});
    game.app.world().add<engine_api::Transform>(rat, engine_api::Transform{.translation = {500.0F, 0.9F, 0.0F}});
    game.die(rat, gameplay_api::CombatFaction::monster());
    const Entity dummy = game.app.world().spawn_named("dummy").value_or(Entity{});
    game.app.world().add<gameplay_api::PlayerId>(dummy, gameplay_api::PlayerId{.value = 1});
    game.app.world().add<engine_api::Transform>(dummy, engine_api::Transform{.translation = {500.0F, 0.9F, 0.0F}});
    game.die(dummy, gameplay_api::CombatFaction::player());
    auto& world = game.app.world();
    EXPECT_FALSE(world.has<engine_api::PhysicsTeleport>(rat));
    EXPECT_FALSE(world.has<engine_api::PhysicsTeleport>(dummy));
    EXPECT_TRUE(world.resource<Revived>().targets.empty());
}

}  // namespace
}  // namespace retreat::modules_death_return
