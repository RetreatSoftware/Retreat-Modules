#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_module_fox_walk/module.hpp"

// Replaces the Rust tests of crates/retreat_module_fox_walk (src/lib.rs and tests/).
namespace retreat::modules_fox_walk {
namespace {

struct Harness {
    engine_api::App app;

    engine_api::World& world() {
        return app.world();
    }
    // Empty on success, else the error text.
    std::string run(const std::string& line) {
        const auto result = engine_api::run_command_line(world(), line);
        return result.has_value() ? std::string() : result.error().message;
    }

    engine_api::Entity fox{};

    Harness() {
        install_fox_walk(app);
        fox = world().spawn_named("fox").value_or(engine_api::Entity{});
    }
    std::vector<engine_api::ClipPlayback> playback() {
        return world().get<engine_api::AnimationPlayback>(fox).clips;
    }
};

TEST(FoxWalk, StandingStillPlaysOnlySurvey) {
    for (const float speed : {0.0F, idle_max_speed}) {
        const auto clips = clips_for_speed(speed);
        ASSERT_EQ(clips.size(), 1U);
        EXPECT_EQ(clips[0].clip, "Survey");
        EXPECT_EQ(clips[0].weight, 1.0F);
    }
}

TEST(FoxWalk, FullWalkAndFullRunAreSingleClips) {
    const auto walking = clips_for_speed(walk_speed);
    ASSERT_EQ(walking.size(), 2U) << "walk blends toward run from here";
    EXPECT_EQ(walking[0].clip, "Walk");
    EXPECT_EQ(walking[0].weight, 1.0F);
    for (const float speed : {run_speed, max_speed}) {
        const auto running = clips_for_speed(speed);
        ASSERT_EQ(running.size(), 1U);
        EXPECT_EQ(running[0].clip, "Run");
        EXPECT_EQ(running[0].weight, 1.0F);
    }
}

TEST(FoxWalk, BlendsHaveWeightsThatAddUpToOneAndFollowSpeed) {
    for (const float speed : {0.2F, 0.55F, 0.99F, 1.0F, 1.7F, 2.9F}) {
        float total = 0.0F;
        for (const auto& clip : clips_for_speed(speed)) {
            total += clip.weight;
        }
        EXPECT_NEAR(total, 1.0F, 1.0e-5F) << speed;
    }
    const auto halfway = clips_for_speed(2.0F);
    ASSERT_EQ(halfway.size(), 2U);
    EXPECT_EQ(halfway[0].clip, "Walk");
    EXPECT_NEAR(halfway[0].weight, 0.5F, 1.0e-6F);
    EXPECT_EQ(halfway[1].clip, "Run");
}

TEST(FoxWalk, EveryListedClipLoopsAndTheListIsValid) {
    for (const float speed : {0.0F, 0.5F, 1.0F, 2.0F, 5.0F}) {
        const engine_api::AnimationPlayback playback{.clips = clips_for_speed(speed)};
        EXPECT_TRUE(playback.validate().has_value()) << speed;
        for (const auto& clip : playback.clips) {
            EXPECT_TRUE(clip.looping);
        }
    }
}

TEST(FoxWalk, SetSpeedWritesTheClipsForThatSpeedAndALaterOneReplacesThem) {
    Harness game;
    EXPECT_EQ(game.run("fox.set_speed fox 2"), "");
    ASSERT_EQ(game.playback().size(), 2U);
    EXPECT_EQ(game.playback()[0].clip, "Walk");
    EXPECT_EQ(game.playback()[1].clip, "Run");
    EXPECT_EQ(game.run("fox.set_speed fox 0"), "");
    ASSERT_EQ(game.playback().size(), 1U);
    EXPECT_EQ(game.playback()[0].clip, "Survey");
}

TEST(FoxWalk, ErrorsNameTheCommandTheValueAndTheFix) {
    Harness game;
    EXPECT_NE(game.run("fox.set_speed fox 99").find("<speed> must be from 0 to 10, got 99"), std::string::npos);
    EXPECT_NE(game.run("fox.set_speed ghost 1").find("expected exactly one entity named `ghost`, found 0"),
              std::string::npos);
    EXPECT_NE(game.run("fox.set_speed fox").find("usage: fox.set_speed <model> <speed>"), std::string::npos);
}

}  // namespace
}  // namespace retreat::modules_fox_walk
