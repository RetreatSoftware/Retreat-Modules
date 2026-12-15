// Replaces the tests of `tests/character_movement/module.rs`: the module in an app (commands, local input, what a
// client sends) without a physics engine. With real physics and the network it is checked by the verify scripts.
#include "retreat_module_character_movement/module.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/analog_input.hpp"
#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/character_motion.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/damage.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_character_movement/state.hpp"

namespace retreat::modules_character_movement {
namespace {

namespace api = engine_api;
using gameplay_api::LookAngles;
using gameplay_api::PlayerId;
using gameplay_api::Vec3;

struct Fixture {
    api::App app;

    Fixture() {
        install_character_movement(app);
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value());
    }
    [[nodiscard]] api::World& world() {
        return app.world();
    }
    api::Entity character(std::uint32_t id) {
        const gameplay_api::CharacterSize size{};
        const api::Entity entity =
            world().spawn_named(gameplay_api::player_entity_name({.value = id})).value_or(api::Entity{});
        world().add<PlayerId>(entity, PlayerId{.value = id});
        world().add<api::PhysicsBody>(entity, api::PhysicsBody::character(size.capsule_half_height(), size.radius));
        world().add<api::Transform>(entity);
        world().add<api::PhysicsVelocity>(entity);
        // As the engine would report on flat ground.
        world().add<api::CharacterGround>(entity, api::CharacterGround{.grounded = true});
        return entity;
    }
    // One tick, with the engine's input update done by hand.
    void tick(int count = 1) {
        for (int i = 0; i < count; ++i) {
            const auto& actions = world().resource<const api::InputActions>();
            world().resource<api::AnalogInput>().update(
                [&actions](std::string_view action) { return actions.is_held(action); });
            app.run_fixed_tick();
        }
    }
    [[nodiscard]] std::string error_of(std::string_view line) {
        const auto result = api::run_command_line(world(), line);
        return result ? std::string() : result.error().message;
    }
    void ok(std::string_view line) {
        EXPECT_EQ(error_of(line), "") << line;
    }
    // Runs a line as sent by player 0 (no local devices involved).
    void as_player(std::string_view line) {
        world().resource<api::NetCommandSender>().client_id = 0;
        ok(line);
        world().resource<api::NetCommandSender>().client_id.reset();
    }
    void solo(std::uint32_t id) {
        world().resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = id};
    }
    [[nodiscard]] Vec3 wanted(api::Entity entity) {
        return world().get<const api::PhysicsVelocitySet>(entity).value;
    }
    [[nodiscard]] const MovementState& state(api::Entity entity) {
        return world().get<const MovementState>(entity);
    }
    [[nodiscard]] bool sprinting(api::Entity entity) {
        return world().get<const gameplay_api::Sprinting>(entity).sprinting;
    }
};

TEST(CharacterMovement, TheSoloPlayersAxesMoveItsBody) {
    Fixture f;
    const api::Entity entity = f.character(0);
    f.solo(0);
    ASSERT_TRUE(f.world().resource<api::AnalogInput>().force_axis(advance_axis, 1.0F).has_value());
    f.tick(2);
    EXPECT_LT(f.wanted(entity).z, 0.0F);
}

TEST(CharacterMovement, TheMouseTurnsTheViewWithinThePitchLimit) {
    Fixture f;
    const api::Entity entity = f.character(0);
    f.solo(0);
    f.tick();
    f.world().resource<api::AnalogInput>().add_look({-100.0F, -10000.0F});
    f.tick();
    const LookAngles look = f.world().get<const LookAngles>(entity);
    EXPECT_NEAR(look.yaw, 0.22F, 1.0e-5F);
    EXPECT_NEAR(look.pitch, 85.0F * 3.14159265F / 180.0F, 1.0e-5F);
}

TEST(CharacterMovement, AClientQueuesOneInputLineATickForItsOwnCharacterOnly) {
    Fixture f;
    f.character(0);
    const api::Entity mine = f.character(1);
    f.world().resource<api::NetLocalClient>().client_id = 1;
    f.world().resource<api::NetInputQueue>().accepting = true;
    f.tick();
    EXPECT_EQ(f.world().resource<api::NetInputQueue>().lines, std::vector<std::string>{"movement.input 0 0 0 0 0 0 0"});
    f.ok("movement.input 0.5 1 1.5 -0.25 1 0 1");
    const PlayerInput input = f.state(mine).input;
    EXPECT_EQ(input, (PlayerInput{.strafe = 0.5F, .advance = 1.0F, .sprint = true, .jump = false, .dash = true}));
    EXPECT_EQ(f.world().get<const LookAngles>(mine).yaw, 1.5F);
}

TEST(CharacterMovement, AServerHasNoLocalPlayerAndLeavesInputsAlone) {
    Fixture f;
    const api::Entity entity = f.character(0);
    f.tick();
    f.world().get<MovementState>(entity).input.advance = 1.0F;
    f.tick();
    EXPECT_EQ(f.state(entity).input.advance, 1.0F);
}

TEST(CharacterMovement, BadInputIsRefused) {
    Fixture f;
    f.character(0);
    f.solo(0);
    f.tick();
    const std::vector<std::pair<std::string, std::string>> cases{
        {"movement.input nan 0 0 0 0 0 0", "finite"},
        {"movement.input 0 0 inf 0 0 0 0", "finite"},
        {"movement.input 0 0 0 0 2 0 0", "0 or 1"},
        {"movement.input 0 0 0", "usage: movement.input"},
        {"assert.movement_near 0 9 9 9 0.1", "stands at"},
        {"assert.movement_near me 9 9 9 0.1", "player 0 stands at"},
        {"assert.movement_near you 9 9 9 0.1", "a number or `me`"},
        {"assert.movement_grounded 7 true", "no character"},
    };
    for (const auto& [line, expected] : cases) {
        const std::string error = f.error_of(line);
        EXPECT_NE(error.find(expected), std::string::npos) << line << ": " << error;
    }
}

TEST(CharacterMovement, ACharacterGetsTheEnginesStepHandling) {
    Fixture f;
    const api::Entity entity = f.character(0);
    f.tick();
    const auto stepping = f.world().get<const api::CharacterStepping>(entity);
    EXPECT_EQ(stepping.max_step_height, 0.35F);
    EXPECT_EQ(stepping.max_slope_degrees, 45.0F);
}

// In Rust a body has its velocity from the moment it is spawned; here the engine may add it after this tick's systems.
TEST(CharacterMovement, ABodyTheEngineHasNotMadeYetAlreadyMoves) {
    Fixture f;
    const api::Entity entity = f.character(0);
    f.world().remove<api::PhysicsVelocity>(entity);
    f.solo(0);
    f.tick(1);
    EXPECT_TRUE(f.world().has<api::PhysicsVelocitySet>(entity));
    EXPECT_TRUE(f.world().has<gameplay_api::Sprinting>(entity));
}

TEST(CharacterMovement, ARespawnTeleportsTheCharacterAndEndsItsDash) {
    Fixture f;
    const api::Entity entity = f.character(0);
    const api::Entity other = f.character(1);
    f.tick();
    f.world().get<MovementState>(entity).dash_cooldown_ticks = 50;
    gameplay_api::write_message(
        f.world(),
        gameplay_api::PlayerRespawned{.player = {.value = 0}, .spawn = {.feet = {3.0F, 0.0F, 4.0F}, .yaw = 1.5F}});
    f.tick();
    const Vec3 at = f.world().get<const api::PhysicsTeleport>(entity).position;
    EXPECT_EQ(at, (Vec3{3.0F, 0.9F, 4.0F}));
    EXPECT_FALSE(f.world().has<api::PhysicsVelocitySet>(entity));
    EXPECT_EQ(f.world().get<const LookAngles>(entity).yaw, 1.5F);
    EXPECT_EQ(f.state(entity).dash_cooldown_ticks, 0U);
    EXPECT_FALSE(f.world().has<api::PhysicsTeleport>(other));
}

TEST(CharacterMovement, AViewCanBeAssertedTheShortWayRound) {
    Fixture f;
    f.character(0);
    f.tick();
    f.ok("assert.movement_look 0 6.2831 0.01");
    EXPECT_NE(f.error_of("assert.movement_look 0 1 0.01").find("looks towards yaw 0"), std::string::npos);
}

TEST(CharacterMovement, SprintAndDashSpendStaminaAndStopWithoutIt) {
    Fixture f;
    const api::Entity entity = f.character(0);
    f.world().add<gameplay_api::Vitals>(entity, gameplay_api::Vitals::full(10, 0));
    f.tick();
    // Sprint forward, then dash.
    f.as_player("movement.input 0 1 0 0 1 0 0");
    f.tick(32);
    const gameplay_api::Vitals after_sprint = f.world().get<const gameplay_api::Vitals>(entity);
    EXPECT_LT(after_sprint.stamina(), 10U);
    EXPECT_GT(after_sprint.stamina_rest_ticks, 0U);
    f.as_player("movement.input 0 1 0 0 0 0 1");
    f.tick();
    EXPECT_EQ(f.state(entity).dashes, 0U) << "not enough stamina for a dash";
    f.world().add<gameplay_api::Vitals>(entity, gameplay_api::Vitals::full(30, 0));
    f.as_player("movement.input 0 1 0 0 0 0 0");
    f.tick();
    f.as_player("movement.input 0 1 0 0 0 0 1");
    f.tick();
    EXPECT_EQ(f.state(entity).dashes, 1U);
    EXPECT_EQ(f.world().get<const gameplay_api::Vitals>(entity).stamina(), 10U);
}

TEST(CharacterMovement, ForcedMotionMovesTheBodyForItsTicks) {
    Fixture f;
    const api::Entity entity = f.character(0);
    f.tick();
    const Vec3 push{20.0F, 0.0F, 0.0F};
    f.world().add<gameplay_api::ForcedMotion>(entity, gameplay_api::ForcedMotion{.velocity = push, .ticks_left = 2});
    f.tick();
    EXPECT_EQ(f.wanted(entity), push);
    f.tick(2);
    EXPECT_EQ(f.world().get<const gameplay_api::ForcedMotion>(entity).ticks_left, 0U);
    EXPECT_NE(f.wanted(entity), push);
}

TEST(CharacterMovement, AnAttackSlowsWalkingStopsSprintingAndSprintingIsShared) {
    Fixture f;
    const api::Entity entity = f.character(0);
    f.tick();
    f.as_player("movement.input 0 1 0 0 1 0 0");
    f.tick(64);
    EXPECT_TRUE(f.sprinting(entity));
    f.world().add<gameplay_api::AttackSlow>(entity, gameplay_api::AttackSlow{.ticks_left = 200, .speed_percent = 50});
    f.tick(128);
    EXPECT_FALSE(f.sprinting(entity));
    EXPECT_EQ(f.world().get<const gameplay_api::AttackSlow>(entity).ticks_left, 72U);
}

TEST(CharacterMovement, AnAttackCancelsTheSprintUntilTheButtonIsPressedAgain) {
    Fixture f;
    const api::Entity entity = f.character(0);
    f.tick();
    f.as_player("movement.input 0 1 0 0 1 0 0");
    f.tick();
    EXPECT_TRUE(f.sprinting(entity));
    f.world().add<gameplay_api::StopSprint>(entity);
    f.tick();
    EXPECT_FALSE(f.sprinting(entity));
    EXPECT_FALSE(f.world().has<gameplay_api::StopSprint>(entity)) << "taken away";
    // Still held: still no sprint.
    f.tick(10);
    EXPECT_FALSE(f.sprinting(entity));
    // Let go and pressed again: sprinting.
    f.as_player("movement.input 0 1 0 0 0 0 0");
    f.tick();
    f.as_player("movement.input 0 1 0 0 1 0 0");
    f.tick();
    EXPECT_TRUE(f.sprinting(entity));
}

TEST(CharacterMovement, AClickTakesTheCursorOnlyWhileThisMachinesPlayerHasACharacter) {
    Fixture f;
    f.world().init_resource<api::CursorCapture>();
    const auto wanted = [&f] { return f.world().resource<api::CursorCapture>().wanted; };
    const auto& actions = f.world().resource<const api::InputActions>();
    EXPECT_EQ(actions.actions_for_key(api::InputKey::MouseLeft), std::vector<std::string>{"movement_capture_cursor"});
    EXPECT_EQ(actions.command_line("movement_capture_cursor").value_or(""), "movement.capture_cursor");
    // A login screen: nobody plays on this machine yet.
    f.ok("movement.capture_cursor");
    EXPECT_FALSE(wanted());
    // Logged in, on the character list: still no character.
    f.solo(0);
    f.ok("movement.capture_cursor");
    EXPECT_FALSE(wanted());
    // Another player's character does not count.
    f.character(1);
    f.tick();
    f.ok("movement.capture_cursor");
    EXPECT_FALSE(wanted());
    f.character(0);
    f.tick();
    f.ok("movement.capture_cursor");
    EXPECT_TRUE(wanted());
}

// The hit reaction: while HitStun holds, a running character stands still at once, does not sprint, jump or dash, and
// a push (forced motion) ends; once the stun is over it moves again.
TEST(CharacterMovement, AHitStunHoldsTheCharacterStillWithNoSprintJumpDashOrPush) {
    Fixture f;
    const api::Entity entity = f.character(0);
    f.tick();
    f.as_player("movement.input 0 1 0 0 1 0 0");
    f.tick(32);
    EXPECT_TRUE(f.sprinting(entity));
    f.world().add<gameplay_api::HitStun>(entity, gameplay_api::HitStun{.ticks_left = 20});
    f.world().add<gameplay_api::ForcedMotion>(
        entity, gameplay_api::ForcedMotion{.velocity = {20.0F, 0.0F, 0.0F}, .ticks_left = 10});
    f.tick();
    EXPECT_EQ(f.wanted(entity), Vec3{}) << "held still at once, the push ignored";
    EXPECT_EQ(f.world().get<const gameplay_api::ForcedMotion>(entity).ticks_left, 0U) << "the push ended";
    EXPECT_FALSE(f.sprinting(entity));
    // Jump and dash pressed during the stun: neither starts.
    f.as_player("movement.input 0 1 0 0 0 1 1");
    f.tick();
    EXPECT_EQ(f.state(entity).jumps, 0U);
    EXPECT_EQ(f.state(entity).dashes, 0U);
    EXPECT_EQ(f.wanted(entity), Vec3{});
    // The stun over (its owner, the health module, counts it down): walking again.
    f.world().add<gameplay_api::HitStun>(entity, gameplay_api::HitStun{.ticks_left = 0});
    f.as_player("movement.input 0 1 0 0 0 0 0");
    f.tick(2);
    EXPECT_LT(f.wanted(entity).z, 0.0F) << "moving again";
}

}  // namespace
}  // namespace retreat::modules_character_movement
