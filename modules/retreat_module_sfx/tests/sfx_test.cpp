#include <gtest/gtest.h>

#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_module_sfx/module.hpp"

// Each test replaces the Rust test of crates/retreat_module_sfx/tests with the same name in CamelCase.
namespace retreat::modules_sfx {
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

    Harness() {
        install_sfx(app);
    }
    std::vector<std::pair<std::string, engine_api::SoundPlayback>> sounds() {
        std::vector<std::pair<std::string, engine_api::SoundPlayback>> found;
        world().for_each_named_in_name_order<engine_api::SoundPlayback>(
            [&](engine_api::Entity entity, const engine_api::SoundPlayback& sound) {
                found.emplace_back(std::string(world().name_of(entity).value_or("")), sound);
            });
        return found;
    }
};

TEST(Sfx, PlayStartsNumberedOneShotEffects) {
    Harness game;
    EXPECT_EQ(game.run("sfx.play sounds/a.wav"), "");
    EXPECT_EQ(game.run("sfx.play sounds/b.wav"), "");
    const auto all = game.sounds();
    ASSERT_EQ(all.size(), 2U);
    EXPECT_EQ(all[0].first, "sfx_1");
    EXPECT_EQ(all[0].second, engine_api::SoundPlayback::effect("sounds/a.wav"));
    EXPECT_EQ(all[1].first, "sfx_2");
    EXPECT_EQ(all[1].second.kind, engine_api::SoundKind::Effect);
    EXPECT_FALSE(all[1].second.looping);
}

TEST(Sfx, ATakenNameIsSkipped) {
    Harness game;
    EXPECT_TRUE(game.world().spawn_named("sfx_1").has_value());
    EXPECT_EQ(game.run("sfx.play sounds/a.wav"), "");
    ASSERT_EQ(game.sounds().size(), 1U);
    EXPECT_EQ(game.sounds()[0].first, "sfx_2");
}

TEST(Sfx, MusicReplacesMusicAndOffStopsIt) {
    Harness game;
    EXPECT_EQ(game.run("sfx.music sounds/one.wav"), "");
    EXPECT_EQ(game.run("sfx.music sounds/two.wav"), "");
    const auto all = game.sounds();
    ASSERT_EQ(all.size(), 1U) << "only one music entity at a time";
    EXPECT_EQ(all[0].first, music_entity_name);
    EXPECT_EQ(all[0].second, engine_api::SoundPlayback::music("sounds/two.wav"));
    EXPECT_EQ(game.run("sfx.music off"), "");
    EXPECT_TRUE(game.sounds().empty());
}

TEST(Sfx, TheBeepActionIsBoundToPAndRunsPlay) {
    Harness game;
    const auto& actions = game.world().resource<engine_api::InputActions>();
    EXPECT_EQ(actions.keys("sfx_beep"), std::vector<engine_api::InputKey>{engine_api::InputKey::P});
    EXPECT_EQ(actions.command_line("sfx_beep").value_or(""), "sfx.play sounds/beep.wav");
}

TEST(Sfx, ErrorsNameTheCommandAndTheUsage) {
    Harness game;
    EXPECT_NE(game.run("sfx.play").find("usage: sfx.play <path>"), std::string::npos);
    EXPECT_NE(game.run("sfx.play   ").find("usage: sfx.play <path>"), std::string::npos);
}

}  // namespace
}  // namespace retreat::modules_sfx
