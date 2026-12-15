// The launcher with only the engine API and the contract: casts are faked by one wall across -Z. Real flights,
// prediction and packet loss are checked in the game. Replaces every test of
// crates/retreat_module_projectile_launcher/tests/projectile_launcher/main.rs:
// firing_uses_a_rocket_and_creates_it_at_the_eyes, a_rocket_flies_explodes_on_a_wall_once_and_is_removed,
// the_blast_falls_off_and_hurts_the_shooter_less, a_wall_between_shields_from_the_blast,
// the_dead_are_not_hurt_and_do_not_shoot, a_rocket_that_hits_nothing_explodes_at_the_end_of_its_life,
// a_client_predicts_the_rocket_and_leaves_the_damage_to_the_server,
// the_own_rocket_is_smoothed_and_anothers_is_drawn_in_the_past,
// the_held_button_fires_at_the_fire_rate_and_an_empty_magazine_reloads, the_blast_numbers_are_a_straight_line,
// a_new_match_removes_the_rockets_in_flight, an_explosion_stays_inside_its_blast_radius,
// the_launch_and_the_explosion_are_heard_where_they_happen.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retreat_coresdk_math/scalar.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/physics_queries.hpp"
#include "retreat_engine_api/render_smoothing.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/visual_effects.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_gameplay_api/damage.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/match_state.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_module_projectile_launcher/config.hpp"
#include "retreat_module_projectile_launcher/flight.hpp"
#include "retreat_module_projectile_launcher/module.hpp"
#include "retreat_module_projectile_launcher/state.hpp"

namespace retreat::modules_projectile_launcher {
namespace {

namespace api = engine_api;
using gameplay_api::PlayerId;
using gameplay_api::Vec3;

// A wall across the world at this z, if there is one.
struct Wall {
    std::optional<float> z;
};

api::CastHit wall_hit(api::World& world, float distance, Vec3 point) {
    return api::CastHit{
        .entity = world.spawn(), .name = "wall", .distance = distance, .point = point, .normal = {0.0F, 0.0F, 1.0F}};
}

std::optional<api::CastHit> wall_shape(api::World& world, const api::ShapeCast& cast) {
    const auto wall = world.resource<Wall>().z;
    if (!wall || cast.shape.type != api::PhysicsShapeType::Ball || !(cast.direction.z < 0.0F)) {
        return std::nullopt;
    }
    const float travel = (cast.origin.z - cast.shape.radius - *wall) / -cast.direction.z;
    if (travel < 0.0F || travel > cast.max_distance) {
        return std::nullopt;
    }
    return wall_hit(world, travel, cast.origin);
}

std::optional<api::CastHit> wall_ray(api::World& world, const api::RayCast& cast) {
    const auto wall = world.resource<Wall>().z;
    if (!wall) {
        return std::nullopt;
    }
    const float end = cast.origin.z + cast.direction.z * cast.max_distance;
    if (!((cast.origin.z - *wall) * (end - *wall) < 0.0F)) {
        return std::nullopt;
    }
    return wall_hit(world, coresdk_math::abs_of(cast.origin.z - *wall), cast.origin);
}

// Every DamageRequested the ticks wrote: messages are cleared at the end of each tick, so a system keeps them.
struct Asked {
    std::vector<gameplay_api::DamageRequested> requests;
};

void keep_requests(api::World& world) {
    const auto written = gameplay_api::read_messages<gameplay_api::DamageRequested>(world);
    auto& asked = world.resource<Asked>().requests;
    asked.insert(asked.end(), written.begin(), written.end());
}

// Players 1 (at the origin, this machine's) and 2 (`distance_of_two` metres along -Z).
struct Game {
    api::App app;

    explicit Game(float distance_of_two, const LauncherConfig& config = {}) {
        app.world().insert_resource(config);
        app.world().insert_resource(Wall{});
        app.world().insert_resource(api::PhysicsCaster{.ray = &wall_ray, .shape = &wall_shape});
        app.world().insert_resource(Asked{});
        install_projectile_launcher(app);
        app.add_system(api::Schedule::FixedUpdate, api::system_desc("test.keep_requests", &keep_requests, {}, {},
                                                                    {std::string(gameplay_api::gameplay_damage_set)}));
        EXPECT_TRUE(app.finish().has_value());
        for (const std::uint32_t id : {1U, 2U}) {
            const auto entity = app.world().spawn_named(gameplay_api::player_entity_name(PlayerId{.value = id}));
            EXPECT_TRUE(entity.has_value());
            const api::Entity player = entity.value_or(api::Entity{});
            app.world().add<PlayerId>(player, PlayerId{.value = id});
            app.world().add<gameplay_api::Health>(player, gameplay_api::Health::full(100));
            app.world().add<gameplay_api::LookAngles>(player);
            const float z = id == 1 ? 0.0F : -distance_of_two;
            app.world().add<api::Transform>(player, api::Transform{.translation = {0.0F, 0.9F, z}});
        }
        app.world().resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = 1};
        ticks(1);
    }

    [[nodiscard]] api::World& world() {
        return app.world();
    }
    void wall(float z) {
        world().resource<Wall>().z = z;
    }
    [[nodiscard]] bool run(const std::string& line) {
        return api::run_command_line(world(), line).has_value();
    }
    void ok(const std::string& line) {
        const auto result = api::run_command_line(world(), line);
        EXPECT_TRUE(result.has_value()) << line << ": " << (result ? std::string() : result.error().message);
    }
    void ticks(std::uint32_t count) {
        for (std::uint32_t tick = 0; tick < count; ++tick) {
            app.run_fixed_tick();
        }
    }
    // Runs ticks until no rocket flies; returns the damage asked for meanwhile.
    std::vector<gameplay_api::DamageRequested> until_exploded() {
        world().resource<Asked>().requests.clear();
        for (int tick = 0; tick < 400; ++tick) {
            ticks(1);
            if (run("assert.launcher_rockets 0")) {
                return world().resource<Asked>().requests;
            }
        }
        ADD_FAILURE() << "the rocket never exploded";
        return world().resource<Asked>().requests;
    }
    [[nodiscard]] std::vector<std::pair<api::Entity, Rocket>> rockets() {
        std::vector<std::pair<api::Entity, Rocket>> found;
        world().for_each_named_in_name_order<const Rocket>(
            [&found](api::Entity entity, const Rocket& rocket) { found.emplace_back(entity, rocket); });
        return found;
    }
    [[nodiscard]] std::size_t removed_rockets() {
        std::size_t count = 0;
        for (const auto& [entity, rocket] : rockets()) {
            count += world().has<api::RemoveNetEntity>(entity) ? 1U : 0U;
        }
        return count;
    }
    std::vector<api::VisualEffect> effects() {
        return std::exchange(world().resource<api::VisualEffects>().requests, {});
    }
};

TEST(ProjectileLauncher, FiringUsesARocketAndCreatesItAtTheEyes) {
    Game game(30.0F);
    game.ok("launcher.fire 0 0");
    game.ok("assert.launcher_ammo 1 3");
    const auto created = game.rockets();
    ASSERT_EQ(created.size(), 1U);
    EXPECT_EQ(created[0].second.owner.value, 1U);
    const Vec3 at = game.world().get<api::NetPose>(created[0].first).translation;
    EXPECT_NEAR(at.x, 0.0F, 1.0e-5F);
    EXPECT_NEAR(at.y, 1.6F, 1.0e-5F);
    EXPECT_NEAR(at.z, 0.0F, 1.0e-5F);
    EXPECT_EQ(gameplay_api::read_messages<gameplay_api::PlayerFired>(game.world()).size(), 1U);
    EXPECT_FALSE(game.run("launcher.fire 0 0")) << "too soon";
}

TEST(ProjectileLauncher, ARocketFliesExplodesOnAWallOnceAndIsRemoved) {
    Game game(30.0F);
    game.wall(-10.0F);
    game.ok("launcher.fire 0 0");
    game.ticks(10);
    const auto flying = game.rockets();
    ASSERT_EQ(flying.size(), 1U);
    EXPECT_NEAR(game.world().get<api::NetPose>(flying[0].first).translation.z, -25.0F * 10.0F / 64.0F, 1.0e-3F);
    game.ok("assert.launcher_rockets 1");
    game.until_exploded();
    const auto shown = game.effects();
    ASSERT_EQ(shown.size(), blast_look(3.0F).size());
    EXPECT_EQ(shown[0].id, "rocket/local/local/0/boom/core");
    EXPECT_NEAR(shown[0].position.z, -9.85F, 1.0e-3F);
    // One tick short of the removal, the rocket still lingers.
    game.ticks(linger_ticks - 1);
    EXPECT_TRUE(game.effects().empty());
    ASSERT_EQ(game.rockets().size(), 1U);
    EXPECT_EQ(game.removed_rockets(), 0U);
    game.ticks(2);
    ASSERT_EQ(game.rockets().size(), 1U);
    EXPECT_EQ(game.removed_rockets(), 1U);
}

TEST(ProjectileLauncher, TheBlastFallsOffAndHurtsTheShooterLess) {
    // Player 2 stands 1.5 m in front of the wall, player 1 about 1.4 m from the explosion.
    Game game(1.5F);
    game.wall(-3.0F);
    game.ok("launcher.fire 0 0");
    const auto requests = game.until_exploded();
    const auto of = [&requests](std::uint32_t id) {
        const auto found = std::ranges::find_if(
            requests, [id](const gameplay_api::DamageRequested& request) { return request.target.value == id; });
        return found != requests.end() ? std::optional(*found) : std::nullopt;
    };
    const LauncherConfig config;
    const Vec3 at{0.0F, 1.6F, -2.85F};
    const gameplay_api::CharacterSize size;
    const std::uint32_t near = blast_damage(config, distance_to_body(at, {0.0F, 0.9F, -1.5F}, size));
    const std::uint32_t far = blast_damage(config, distance_to_body(at, {0.0F, 0.9F, 0.0F}, size));
    const auto two = of(2);
    const auto one = of(1);
    ASSERT_TRUE(two.has_value());
    ASSERT_TRUE(one.has_value());
    EXPECT_EQ(two.value_or(gameplay_api::DamageRequested{}).amount, near);
    EXPECT_EQ(two.value_or(gameplay_api::DamageRequested{}).cause, gameplay_api::DamageCause::Blast);
    EXPECT_EQ(one.value_or(gameplay_api::DamageRequested{}).amount, far / 2);
    EXPECT_EQ(one.value_or(gameplay_api::DamageRequested{}).attacker, std::optional(PlayerId{.value = 1}));
    EXPECT_LT(far, near);
    EXPECT_LT(near, config.damage);
}

TEST(ProjectileLauncher, AWallBetweenShieldsFromTheBlast) {
    Game game(4.0F);
    game.wall(-3.0F);
    game.ok("launcher.fire 0 0");
    for (const auto& request : game.until_exploded()) {
        EXPECT_NE(request.target.value, 2U);
    }
}

TEST(ProjectileLauncher, TheDeadAreNotHurtAndDoNotShoot) {
    Game game(1.5F);
    game.wall(-3.0F);
    const auto two = game.world().find_by_name(gameplay_api::player_entity_name(PlayerId{.value = 2}));
    ASSERT_TRUE(two.has_value());
    game.world().get<gameplay_api::Health>(two.value_or(api::Entity{})).apply_damage(100);
    game.ok("launcher.fire 0 0");
    const auto requests = game.until_exploded();
    EXPECT_FALSE(requests.empty());
    for (const auto& request : requests) {
        EXPECT_EQ(request.target.value, 1U);
    }
    game.world().resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = 2};
    EXPECT_FALSE(game.run("launcher.fire 0 0"));
}

TEST(ProjectileLauncher, ARocketThatHitsNothingExplodesAtTheEndOfItsLife) {
    Game game(30.0F);
    game.ok("launcher.fire 0 1.2");
    game.ticks(255);
    game.ok("assert.launcher_rockets 1");
    game.ticks(2);
    game.ok("assert.launcher_rockets 0");
}

TEST(ProjectileLauncher, AClientPredictsTheRocketAndLeavesTheDamageToTheServer) {
    Game game(1.5F);
    game.world().resource<api::NetLocalClient>().client_id = 1;
    game.wall(-3.0F);
    game.ok("launcher.fire 0 0");
    EXPECT_TRUE(game.until_exploded().empty());
    const auto shown = game.effects();
    ASSERT_FALSE(shown.empty());
    EXPECT_EQ(shown[0].time, api::EffectTime::Present);
}

TEST(ProjectileLauncher, TheOwnRocketIsSmoothedAndAnothersIsDrawnInThePast) {
    Game game(30.0F);
    game.world().resource<api::NetLocalClient>().client_id = 1;
    game.ok("launcher.fire 0 0");
    const auto other = game.world().spawn_named("rocket/2/5/0");
    ASSERT_TRUE(other.has_value());
    const api::Entity theirs = other.value_or(api::Entity{});
    game.world().add<Rocket>(theirs, Rocket{.owner = {.value = 2}, .direction = {1.0F, 0.0F, 0.0F}});
    game.world().add<api::NetPose>(theirs, api::NetPose{.translation = {0.0F, 1.0F, 0.0F}});
    game.app.run_schedule(api::Schedule::Update);
    EXPECT_TRUE(game.world().has<api::RemoteInterpolation>(theirs));
    EXPECT_TRUE(game.world().has<api::SphereVisual>(theirs));
    std::size_t own = 0;
    for (const auto& [entity, rocket] : game.rockets()) {
        own += game.world().has<api::RenderSmoothing>(entity) && !game.world().has<api::RemoteInterpolation>(entity)
                   ? 1U
                   : 0U;
    }
    EXPECT_EQ(own, 1U);
}

TEST(ProjectileLauncher, TheHeldButtonFiresAtTheFireRateAndAnEmptyMagazineReloads) {
    Game game(30.0F);
    game.world().resource<api::InputActions>().update_held(
        [](api::InputKey key) { return key == api::InputKey::MouseRight; });
    // Shots in ticks 0, 58, 116 and 174 (0.9 s at 64 ticks per second, rounded up).
    game.ticks(175);
    game.ok("assert.launcher_ammo 1 0");
    game.ticks(129);
    game.ok("assert.launcher_ammo 1 3");
}

TEST(ProjectileLauncher, TheBlastNumbersAreAStraightLine) {
    const LauncherConfig config;
    EXPECT_EQ(blast_damage(config, 0.0F), 80U);
    EXPECT_EQ(blast_damage(config, 1.5F), 50U);
    EXPECT_EQ(blast_damage(config, 3.0F), 20U);
    EXPECT_EQ(blast_damage(config, 3.01F), 0U);
    const gameplay_api::CharacterSize size;
    EXPECT_EQ(distance_to_body({0.2F, 0.9F, 0.0F}, {0.0F, 0.9F, 0.0F}, size), 0.0F);
    EXPECT_NEAR(distance_to_body({0.0F, 2.8F, 0.0F}, {0.0F, 0.9F, 0.0F}, size), 1.0F, 1.0e-5F);
}

TEST(ProjectileLauncher, ANewMatchRemovesTheRocketsInFlight) {
    Game game(30.0F);
    game.ok("launcher.fire 0 0");
    game.ticks(3);
    gameplay_api::write_message(game.world(), gameplay_api::MatchRestarted{});
    game.ticks(1);
    EXPECT_EQ(game.removed_rockets(), 1U);
}

TEST(ProjectileLauncher, AnExplosionStaysInsideItsBlastRadius) {
    for (const BlastPart& part : blast_look(3.0F)) {
        EXPECT_LE(coresdk_math::length(part.offset) + part.radius, 3.0F) << part.name;
    }
}

TEST(ProjectileLauncher, TheLaunchAndTheExplosionAreHeardWhereTheyHappen) {
    Game game(30.0F,
              LauncherConfig{.launch_sound = gameplay_api::SoundCue{.path = "sounds/launch.wav", .volume = 0.5F},
                             .explosion_sound = gameplay_api::SoundCue{.path = "sounds/boom.wav", .volume = 0.5F},
                             .reload_sound = std::nullopt});
    game.wall(-10.0F);
    game.ok("launcher.fire 0 0");
    game.until_exploded();
    std::vector<std::pair<std::string, float>> heard;
    for (const auto& event : game.world().resource<api::SoundEvents>().requests) {
        ASSERT_TRUE(event.at.has_value());
        if (heard.empty() || heard.back().first != event.id) {
            heard.emplace_back(event.id, event.at.value_or(api::SoundPosition{}).position.z);
        }
    }
    ASSERT_EQ(heard.size(), 2U);
    EXPECT_EQ(heard[0].first, "rocket/local/local/0/launch");
    EXPECT_TRUE(heard[1].first.ends_with("/boom"));
    EXPECT_LT(heard[1].second, -9.0F);
}

}  // namespace
}  // namespace retreat::modules_projectile_launcher
