// A minimal app that runs fixed ticks one at a time: monsters with only the contract and fake physics casts (port of
// the helpers of tests/monsters/main.rs). Bodies do not move here (no physics); the preview scripts show them walking.
#pragma once

#include <gtest/gtest.h>

#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/lag_compensation.hpp"
#include "retreat_engine_api/physics_queries.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/gate.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/loot.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/progression.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include <numbers>

#include "retreat_engine_api/animation_playback.hpp"
#include "retreat_module_monsters/module.hpp"

namespace retreat::modules_monsters::testing {

namespace api = engine_api;
using gameplay_api::Vec3;

// A plain rat: 20 hit points, a 90 degree bite of 6 after a quarter second.
[[nodiscard]] inline MonsterKind rat_kind() {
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
    kind.loot_table = "rat";
    kind.item_level = 2;
    kind.color = {0.5F, 0.4F, 0.3F};
    kind.scale = 0.7F;
    return kind;
}

// A ranged kind (the testbed's cave spider in little): it spits from 11 m, backs away below 4 m and throws a glob at the
// end of its half-second wind-up.
[[nodiscard]] inline MonsterKind spitter_kind() {
    MonsterKind kind = rat_kind();
    kind.id = "spitter";
    kind.name = "Spitter";
    kind.notice_radius = 14.0F;
    kind.speed = 1.6F;
    kind.attack = MonsterAttack{.damage = 7,
                                .reach = 11.0F,
                                .arc_degrees = 0.0F,
                                .windup_seconds = 0.5F,
                                .recover_seconds = 0.5F,
                                .commit_aim = false};
    kind.ranged = MonsterRanged{.keep_distance = 4.0F,
                                .back_speed = 0.5F,
                                .projectile = MonsterProjectile{.muzzle_forward = 0.375F,
                                                                .muzzle_side = 0.0F,
                                                                .muzzle_height = 0.14F,
                                                                .launch_pitch_degrees = 2.0F,
                                                                .launch_yaw_degrees = 0.0F,
                                                                .speed = 9.0F,
                                                                .radius = 0.09F,
                                                                .flight = 14.0F,
                                                                .color = {0.65F, 0.95F, 0.25F},
                                                                .glow = 2.5F}};
    return kind;
}

inline MonsterClip clip(const std::string& name, float seconds) {
    return MonsterClip{.name = name, .seconds = seconds};
}

// A rat with the giant rat's clips, size, half-second bite and notice.
inline MonsterKind giant_rat() {
    MonsterKind kind = rat_kind();
    kind.return_speed = 1.5F;
    kind.notice_seconds = 0.6F;
    kind.death_seconds = 1.2F;
    kind.attack.windup_seconds = 0.5F;
    kind.attack.recover_seconds = 0.6F;
    kind.size = gameplay_api::CharacterSize{.radius = 0.32F, .height = 0.651F, .eye_height = 0.45F};
    MonsterModel model;
    model.path = "models/monsters/giant_rat/giant_rat_skinned.glb";
    model.scale = 1.0F;
    model.yaw = std::numbers::pi_v<float>;
    model.clips_file = "models/monsters/giant_rat/giant_rat_animations.glb";
    model.masks = {api::BoneMask{.name = "head", .joints = {"head"}}};
    model.clips.idle = clip("idle", 3.0F);
    model.clips.walk = MonsterGait{.clip = clip("walk", 0.3667F), .speed = 1.5F};
    model.clips.run = MonsterGait{.clip = clip("run", 0.3333F), .speed = 4.5F};
    model.clips.walk_from = 0.3F;
    model.clips.run_from = 3.0F;
    model.clips.attack = MonsterAttackClip{.clip = clip("bite", 1.1F), .hit_seconds = 0.5F};
    model.clips.hit = MonsterHitClip{.clip = clip("hit", 0.3333F), .moving_mask = "head"};
    model.clips.notice = clip("notice", 0.6F);
    model.clips.death = clip("death", 1.2F);
    model.clips.crossfade_seconds = 0.15F;
    model.tinted = false;
    kind.model = model;
    return kind;
}

[[nodiscard]] inline std::optional<api::Entity> find(api::World& world, const std::string& name) {
    const auto found = world.find_by_name(name);
    if (!found || world.has<api::RetiredEntity>(*found)) {
        return std::nullopt;
    }
    return *found;
}

// What the world's physics says: every ball of a swing meets the player `ada` (when it is there).
[[nodiscard]] inline std::vector<api::CastHit> arc_meets_ada(api::World& world, const api::ArcCast&, double) {
    const auto ada = find(world, "ada");
    if (!ada) {
        return {};
    }
    return {api::CastHit{.entity = *ada, .name = "ada", .distance = 0.5F, .point = {}, .normal = {0.0F, 1.0F, 0.0F}}};
}

[[nodiscard]] inline std::optional<api::CastHit> no_lag_ray(api::World&, const api::RayCast&, double) {
    return std::nullopt;
}

[[nodiscard]] inline std::optional<api::CastHit> no_lag_shape(api::World&, const api::ShapeCast&, double) {
    return std::nullopt;
}

// The physics casts a flying glob makes: a `rock` body stops it (a wall), else the player `ada`.
[[nodiscard]] inline std::optional<api::CastHit> glob_meets(api::World& world, const api::ShapeCast&) {
    std::string name = "rock";
    auto entity = find(world, name);
    if (!entity) {
        name = "ada";
        entity = find(world, name);
    }
    if (!entity) {
        return std::nullopt;
    }
    return api::CastHit{.entity = *entity, .name = name, .distance = 0.5F, .point = {}, .normal = {0.0F, 1.0F, 0.0F}};
}

[[nodiscard]] inline std::optional<api::CastHit> no_physics_ray(api::World&, const api::RayCast&) {
    return std::nullopt;
}

[[nodiscard]] inline std::vector<api::CastHit> no_physics_arc(api::World&, const api::ArcCast&) {
    return {};
}

// What the systems wrote, copied as they are written (messages live one tick).
struct Seen {
    std::vector<std::pair<api::Entity, std::uint32_t>> hits;
    std::vector<std::pair<api::Entity, std::uint32_t>> xp;
    std::vector<gameplay_api::BossDefeated> bosses;
};

inline void record(api::World& world) {
    Seen& seen = world.resource<Seen>();
    for (const auto& hit : gameplay_api::read_messages<gameplay_api::HitRequested>(world)) {
        seen.hits.emplace_back(hit.target, hit.amount);
    }
    for (const auto& award : gameplay_api::read_messages<gameplay_api::XpAwarded>(world)) {
        seen.xp.emplace_back(award.body, award.amount);
    }
    for (const auto& defeat : gameplay_api::read_messages<gameplay_api::BossDefeated>(world)) {
        seen.bosses.push_back(defeat);
    }
}

// A stand-in for the health module: every requested hit is applied (and noted for bites).
inline void apply_hits(api::World& world) {
    for (const auto& hit : gameplay_api::read_messages<gameplay_api::HitRequested>(world)) {
        gameplay_api::write_message(world, gameplay_api::HitApplied{.target = hit.target,
                                                                    .attacker = hit.attacker,
                                                                    .amount = hit.amount,
                                                                    .kind = hit.kind,
                                                                    .blocked = false,
                                                                    .remaining = 0});
    }
}

class MonstersApp {
public:
    // `tier` and `boss` shape the one dungeon and the rat; `kinds` are the game's monster data.
    explicit MonstersApp(std::vector<MonsterKind> kinds = {rat_kind(), spitter_kind()}, bool health_stand_in = false,
                         std::uint32_t tier = 1) {
        app.insert_resource(api::SimulationRng::from_seed(3));
        app.insert_resource(api::SimulationSeed{.value = 3});
        app.insert_resource(api::LagCaster{.ray = &no_lag_ray, .shape = &no_lag_shape, .arc = &arc_meets_ada});
        app.insert_resource(
            api::PhysicsCaster{.ray = &no_physics_ray, .shape = &glob_meets, .arc = &no_physics_arc});
        gameplay_api::ItemBase gold;
        gold.id = "gold";
        gold.name = "Gold";
        gold.size = {1, 1};
        gold.max_stack = 100;
        gameplay_api::GridItemCatalog catalog;
        catalog.bases.push_back(gold);
        catalog.rarities.push_back(gameplay_api::ItemRarity{
            .id = "common", .name = "Common", .weight = 1, .affixes = {0, 0}, .color = {1.0F, 1.0F, 1.0F}});
        app.insert_resource(catalog);
        app.insert_resource(gameplay_api::LootTables{
            .tables = {gameplay_api::LootTable{.id = "rat", .items = {0, 0}, .gold = {5, 5}, .bases = {}}},
            .gold_base = "gold"});
        app.insert_resource(MonstersConfig{.kinds = std::move(kinds)});
        install_monsters(app);
        app.world().init_resource<Seen>();
        app.add_system(api::Schedule::FixedUpdate,
                       api::system_desc("test.record", &record, {std::string(gameplay_api::gameplay_respawned_set)}));
        if (health_stand_in) {
            app.add_system(api::Schedule::FixedUpdate, api::system_desc("test.apply_hits", &apply_hits, {}, {},
                                                                        {std::string(gameplay_api::gameplay_damage_set)}));
        }
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value()) << (finished ? "" : finished.error().message);
        app.world().insert_resource(gameplay_api::MonsterSpots{.spots = {gameplay_api::MonsterSpot{
                                        .name = "den", .kind = "rat", .feet = {500.0F, 0.0F, 0.0F}, .yaw = 0.0F}}});
        app.world().insert_resource(gameplay_api::MapAreas{
            .areas = {gameplay_api::Area{.id = gameplay_api::AreaId{"dungeon"},
                                         .name = "Dungeon",
                                         .rules = gameplay_api::AreaRules{.safe = false,
                                                                          .pvp = true,
                                                                          .tier = tier,
                                                                          .max_entry_level = std::nullopt},
                                         .min = {450.0F, -50.0F},
                                         .max = {550.0F, 50.0F},
                                         .home = true}}});
    }

    // The error text of a command line; empty when it succeeded.
    [[nodiscard]] std::string error_of(const std::string& line) {
        const auto result = api::run_command_line(app.world(), line);
        return result ? std::string{} : result.error().message;
    }

    void ok(const std::string& line) {
        EXPECT_EQ(error_of(line), "") << line;
    }

    void ticks(std::uint32_t count = 1) {
        for (std::uint32_t index = 0; index < count; ++index) {
            app.run_fixed_tick();
        }
    }

    // One frame of the render schedule (the looks the render-only systems dress).
    void update() {
        app.run_schedule(api::Schedule::Update);
    }

    [[nodiscard]] api::World& world() {
        return app.world();
    }

    [[nodiscard]] api::Entity entity(const std::string& name) {
        const auto found = find(world(), name);
        EXPECT_TRUE(found.has_value()) << name;
        return found.value_or(api::Entity{});
    }

    // A player at x on the dungeon floor.
    api::Entity player(float x, const std::string& name = "ada", std::uint32_t id = 0) {
        const auto spawned = world().spawn_named(name);
        EXPECT_TRUE(spawned.has_value());
        const api::Entity body = spawned.value_or(api::Entity{});
        world().add<gameplay_api::PlayerId>(body, gameplay_api::PlayerId{.value = id});
        world().add<api::Transform>(body, api::Transform{.translation = {x, 0.9F, 0.0F}});
        world().add<gameplay_api::Health>(body, gameplay_api::Health::full(100));
        world().add<gameplay_api::CombatFaction>(body, gameplay_api::CombatFaction::player());
        return body;
    }

    void move_to(api::Entity body, float x) {
        world().add<api::Transform>(body, api::Transform{.translation = {x, 0.9F, 0.0F}});
    }

    // The monster of the spot `den` is struck down in this tick (what the health module would report).
    void rat_dies(std::optional<api::Entity> killer = std::nullopt) {
        gameplay_api::write_message(world(), gameplay_api::CombatantDied{.victim = entity("monster_den_1"),
                                                                         .faction = gameplay_api::CombatFaction::monster(),
                                                                         .killer = killer,
                                                                         .position = {500.0F, 0.9F, 0.0F}});
        ticks();
    }

    api::App app;
};

}  // namespace retreat::modules_monsters::testing
