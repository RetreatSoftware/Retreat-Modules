// Replaces tests/monsters/art_zones.rs: the_rule_draws_only_monsters_in_wanted_areas,
// a_monster_loses_its_look_while_its_area_is_not_wanted_and_gets_it_back. Also checks that the looks systems run in the
// Rust plugin's chained order (no Rust test: Bevy's `.chain()` guaranteed it).
#include "retreat_module_monsters/looks.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/art_zones.hpp"
#include "retreat_engine_api/character_visual.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_module_monsters/config.hpp"
#include "retreat_module_monsters/module.hpp"

namespace retreat::modules_monsters {
namespace {

engine_api::WantedArtZones only(std::set<std::string, std::less<>> zones) {
    engine_api::WantedArtZones wanted;
    wanted.only = std::move(zones);
    return wanted;
}

MonsterKind rat() {
    MonsterKind kind;
    kind.id = "rat";
    kind.name = "Rat";
    kind.health = 20;
    kind.speed = 3.0F;
    kind.notice_radius = 8.0F;
    kind.leash_radius = 15.0F;
    kind.attack = MonsterAttack{.damage = 6,
                                .reach = 1.5F,
                                .arc_degrees = 90.0F,
                                .windup_seconds = 0.25F,
                                .recover_seconds = 0.5F,
                                .commit_aim = false};
    kind.respawn_seconds = 2.0F;
    kind.xp = 25;
    kind.item_level = 2;
    kind.color = {0.5F, 0.4F, 0.3F};
    kind.scale = 0.7F;
    return kind;
}

// The module with one rat spot in a dungeon area, driven tick by tick and frame by frame.
struct LooksApp {
    engine_api::App app;

    LooksApp() {
        MonstersConfig config;
        config.kinds = {rat()};
        app.insert_resource(config);
        app.insert_resource(engine_api::SimulationRng::from_seed(3));
        install_monsters(app);
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value());
        engine_api::World& world = app.world();
        world.resource<gameplay_api::MonsterSpots>().spots = {
            gameplay_api::MonsterSpot{.name = "den", .kind = "rat", .feet = {500.0F, 0.0F, 0.0F}, .yaw = 0.0F}};
        world.resource<gameplay_api::MapAreas>().areas = {
            gameplay_api::Area{.id = {.value = "dungeon"},
                               .name = "Dungeon",
                               .rules = {.safe = false, .pvp = true, .tier = 1, .max_entry_level = std::nullopt},
                               .min = {450.0F, -50.0F},
                               .max = {550.0F, 50.0F},
                               .home = true}};
    }

    void tick() {
        app.run_fixed_tick();
    }

    // One frame of the looks (a fixed tick's worth of virtual time).
    void frame() {
        app.world().resource<engine_api::VirtualTime>().advance(engine_api::default_fixed_timestep_ns);
        app.run_schedule(engine_api::Schedule::Update);
    }

    [[nodiscard]] engine_api::Entity find(std::string_view name) {
        const auto found = app.world().find_by_name(name);
        EXPECT_TRUE(found.has_value()) << name;
        return found.value_or(engine_api::Entity{});
    }
};

TEST(MonsterLooks, TheRuleDrawsOnlyMonstersInWantedAreas) {
    const engine_api::WantedArtZones city = only({"city"});
    EXPECT_FALSE(monster_drawn_here(&city, "dungeon"));
    EXPECT_TRUE(monster_drawn_here(&city, "city"));
    EXPECT_TRUE(monster_drawn_here(&city, std::nullopt)) << "outside every area: always drawn";
    const engine_api::WantedArtZones all;
    EXPECT_TRUE(monster_drawn_here(&all, "dungeon"));
    EXPECT_TRUE(monster_drawn_here(nullptr, "dungeon")) << "no art zones: always drawn";
}

TEST(MonsterLooks, AMonsterLosesItsLookWhileItsAreaIsNotWantedAndGetsItBack) {
    LooksApp looks;
    looks.tick();
    looks.frame();
    const engine_api::Entity rat_entity = looks.find("monster_den_1");
    EXPECT_TRUE(looks.app.world().has<engine_api::CharacterVisual>(rat_entity)) << "drawn without art zones";

    looks.app.world().insert_resource(only({"city"}));
    looks.frame();
    EXPECT_FALSE(looks.app.world().has<engine_api::CharacterVisual>(rat_entity))
        << "not drawn while only the city's art is wanted";

    looks.app.world().insert_resource(only({"city", "dungeon"}));
    looks.frame();
    EXPECT_TRUE(looks.app.world().has<engine_api::CharacterVisual>(rat_entity))
        << "drawn again once its dungeon is wanted";
}

TEST(MonsterLooks, TheLooksSystemsRunInTheRustPluginsChainedOrder) {
    const LooksApp looks;
    const std::vector<std::string> wanted{
        "monsters.animate",           "monsters.dress",           "monsters.flash_hits",      "monsters.glow",
        "monsters.dress_projectiles", "monsters.show_telegraphs", "monsters.throw_fragments", "monsters.show_marks"};
    std::vector<std::string> ours;
    for (const std::string& id : looks.app.system_order(engine_api::Schedule::Update)) {
        if (std::ranges::find(wanted, id) != wanted.end()) {
            ours.push_back(id);
        }
    }
    EXPECT_EQ(ours, wanted);
}

}  // namespace
}  // namespace retreat::modules_monsters
