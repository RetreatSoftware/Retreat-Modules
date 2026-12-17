// Replaces tests/character_visuals/main.rs: what_a_character_does_follows_its_speed_and_ground,
// a_character_faces_where_it_moves_and_keeps_that_when_it_stops, moving_clips_follow_the_speed,
// players_get_the_model_a_color_each_and_the_clip_for_what_they_do,
// a_still_character_faces_where_it_looks_until_it_moves, others_are_drawn_from_the_server_and_a_server_smooths_nobody,
// another_player_faces_along_its_drawn_movement_not_its_present_velocity,
// drawn_movement_turns_a_character_except_when_still_or_teleported, the_dead_are_hidden_until_they_live_again,
// flat_colors_replace_the_texture_when_the_game_asks, an_invalid_config_is_refused_at_startup.
#include <numbers>

#include "harness.hpp"
#include "retreat_engine_api/character_visual.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/render_smoothing.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_module_character_visuals/locomotion.hpp"

namespace retreat::modules_character_visuals {
namespace {

constexpr float pi = std::numbers::pi_v<float>;

CharacterModel fox() {
    return {.path = "models/Fox.glb",
            .scale = 0.012F,
            .yaw = pi,
            .idle = {.name = "Survey"},
            .walk = {.name = "Walk", .matched_speed = 3.0F},
            .run = {.name = "Run", .matched_speed = 9.0F},
            .air = {.name = "Run"}};
}

CharacterVisualsConfig with_fox() {
    CharacterVisualsConfig config;
    config.model = fox();
    return config;
}

TEST(CharacterVisuals, WhatACharacterDoesFollowsItsSpeedAndGround) {
    const CharacterVisualsConfig config;
    const auto doing = [&](float x, float y, std::optional<bool> grounded) {
        return locomotion_of({x, y, 0.0F}, grounded, config);
    };
    EXPECT_EQ(doing(0.2F, 0.0F, true), Locomotion::Idle);
    EXPECT_EQ(doing(6.0F, 0.0F, true), Locomotion::Walk);
    EXPECT_EQ(doing(9.0F, 0.0F, true), Locomotion::Run);
    EXPECT_EQ(doing(0.0F, 0.0F, false), Locomotion::Air);
    // Without a ground readout the vertical speed decides.
    EXPECT_EQ(doing(0.0F, 0.1F, std::nullopt), Locomotion::Idle);
    EXPECT_EQ(doing(6.0F, -5.0F, std::nullopt), Locomotion::Air);
}

TEST(CharacterVisuals, ACharacterFacesWhereItMovesAndKeepsThatWhenItStops) {
    const CharacterVisualsConfig config;
    EXPECT_EQ(facing_of({0.0F, 0.0F, -1.0F}, 9.0F, config), 0.0F);
    EXPECT_NEAR(facing_of({1.0F, 0.0F, 0.0F}, 9.0F, config), -pi / 2.0F, 1e-6F);
    EXPECT_NEAR(facing_of({-1.0F, 0.0F, 0.0F}, 9.0F, config), pi / 2.0F, 1e-6F);
    EXPECT_EQ(facing_of({0.0F, 5.0F, 0.0F}, 9.0F, config), 9.0F);
}

TEST(CharacterVisuals, MovingClipsFollowTheSpeed) {
    const CharacterModel model = fox();
    const auto walk = clips_for(model, Locomotion::Walk, {6.0F, 0.0F, 0.0F});
    EXPECT_EQ(walk.at(0).clip, "Walk");
    EXPECT_EQ(walk.at(0).speed, 2.0F);
    const auto idle = clips_for(model, Locomotion::Idle, {});
    EXPECT_EQ(idle.at(0).clip, "Survey");
    EXPECT_EQ(idle.at(0).speed, 1.0F);
    const auto fastest = clips_for(model, Locomotion::Walk, {100.0F, 0.0F, 0.0F});
    EXPECT_EQ(fastest.at(0).speed, engine_api::max_clip_speed);
}

TEST(CharacterVisuals, PlayersGetTheModelAColorEachAndTheClipForWhatTheyDo) {
    VisualsApp game(with_fox());
    const auto running = game.player(0, {0.0F, 0.0F, -9.0F});
    const auto jumping = game.player(1, {0.0F, 5.0F, 0.0F}, false);
    game.frame();
    game.ok("assert.visuals_state 0 run");
    game.ok("assert.visuals_state 1 air");
    game.ok("assert.visuals_color 0 0");
    game.ok("assert.visuals_color 1 1");
    game.ok("assert.visuals_facing 0 0 0.01");
    const auto& visual = game.app.world().get<engine_api::CharacterVisual>(running);
    EXPECT_EQ(visual.model, "models/Fox.glb");
    EXPECT_EQ(visual.offset.y, -0.9F);
    EXPECT_EQ(visual.yaw, pi);
    EXPECT_EQ(visual.clips.at(0).clip, "Run");
    const auto first = game.app.world().get<engine_api::EntityColor>(running).color;
    const auto second = game.app.world().get<engine_api::EntityColor>(jumping).color;
    EXPECT_FALSE(first.x == second.x && first.y == second.y && first.z == second.z);
}

TEST(CharacterVisuals, AStillCharacterFacesWhereItLooksUntilItMoves) {
    VisualsApp game;
    const auto entity = game.player(0);
    game.app.world().add<gameplay_api::LookAngles>(entity, gameplay_api::LookAngles{.yaw = 1.0F});
    game.frame();
    game.ok("assert.visuals_facing 0 1 0.001");
    const auto& visual = game.app.world().get<engine_api::CharacterVisual>(entity);
    EXPECT_FALSE(visual.model.has_value());
    EXPECT_EQ(visual.yaw, 1.0F);
}

TEST(CharacterVisuals, OthersAreDrawnFromTheServerAndAServerSmoothsNobody) {
    VisualsApp game(with_fox());
    const auto first = game.player(0);
    const auto second = game.player(1);
    game.frame();
    EXPECT_FALSE(game.has<engine_api::RenderSmoothing>(first));
    EXPECT_FALSE(game.has<engine_api::RemoteInterpolation>(second));
    game.app.insert_resource(engine_api::NetLocalClient{.client_id = 1});
    game.frame();
    EXPECT_TRUE(game.has<engine_api::RenderSmoothing>(first));
    EXPECT_TRUE(game.has<engine_api::RenderSmoothing>(second));
    EXPECT_TRUE(game.has<engine_api::RemoteInterpolation>(first));
    EXPECT_FALSE(game.has<engine_api::RemoteInterpolation>(second)) << "the own character is predicted";
}

TEST(CharacterVisuals, AnotherPlayerFacesAlongItsDrawnMovementNotItsPresentVelocity) {
    VisualsApp game(with_fox());
    game.app.insert_resource(engine_api::NetLocalClient{.client_id = 1});
    // Predicted present: already running along +X. Drawn past: still moving along -Z.
    const auto other = game.player(0, {9.0F, 0.0F, 0.0F});
    game.frame(0.1);
    for (int step = 1; step < 4; ++step) {
        game.app.world().get<engine_api::DrawnPose>(other).translation = {0.0F, 0.0F, -0.5F * static_cast<float>(step)};
        game.frame(0.1);
    }
    game.ok("assert.visuals_facing 0 0 0.01");
    EXPECT_EQ(game.app.world().get<engine_api::CharacterVisual>(other).yaw, pi);
}

TEST(CharacterVisuals, DrawnMovementTurnsACharacterExceptWhenStillOrTeleported) {
    const CharacterVisualsConfig config;
    const auto facing = [&](float ahead, float seconds) {
        return facing_of_drawn_movement({}, {0.0F, 0.0F, -ahead}, seconds, 9.0F, config);
    };
    EXPECT_EQ(facing(0.1F, 0.02F), 0.0F);
    EXPECT_EQ(facing(0.001F, 0.02F), 9.0F);
    EXPECT_EQ(facing(20.0F, 0.02F), 9.0F);
    EXPECT_EQ(facing(0.1F, 0.0F), 9.0F);
}

TEST(CharacterVisuals, TheDeadAreHiddenUntilTheyLiveAgain) {
    VisualsApp game(with_fox());
    const auto entity = game.player(0);
    auto health = gameplay_api::Health::full(10);
    health.apply_damage(10);
    game.app.world().add<gameplay_api::Health>(entity, health);
    game.frame();
    game.ok("assert.visuals_hidden 0 true");
    game.app.world().get<gameplay_api::Health>(entity).restore();
    game.frame();
    game.ok("assert.visuals_hidden 0 false");
}

TEST(CharacterVisuals, FlatColorsReplaceTheTextureWhenTheGameAsks) {
    CharacterVisualsConfig config;
    config.flat_colors = true;
    VisualsApp game(config);
    const auto entity = game.player(0);
    game.frame();
    EXPECT_TRUE(game.has<engine_api::EntityColorFlat>(entity));
}

TEST(CharacterVisuals, AGameThatDoesNotTintPlayersKeepsTheModelsOwnColors) {
    CharacterVisualsConfig config = with_fox();
    config.tint_players = false;
    VisualsApp game(config);
    const auto entity = game.player(0);
    game.app.world().add<engine_api::EntityColor>(entity, engine_api::EntityColor{.color = {0.9F, 0.35F, 0.25F}});
    game.frame();
    EXPECT_FALSE(game.has<engine_api::EntityColor>(entity));
}

TEST(CharacterVisuals, TheDefaultSmoothingIsTheEngines) {
    EXPECT_EQ(CharacterVisualsConfig{}.smoothing.half_life, 0.08F);
}

TEST(CharacterVisuals, AnInvalidConfigIsRefusedAtStartup) {
    CharacterVisualsConfig config;
    config.run_from = 0.0F;
    engine_api::App app;
    app.insert_resource(config);
    try {
        install_character_visuals(app);
        FAIL() << "the config was accepted";
    } catch (const engine_api::FatalError& error) {
        EXPECT_NE(std::string(error.what()).find("run_from"), std::string::npos) << error.what();
    }
}

}  // namespace
}  // namespace retreat::modules_character_visuals
