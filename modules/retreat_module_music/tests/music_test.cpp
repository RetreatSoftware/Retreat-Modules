// Music with only the engine API and the contract libraries (port of tests/music/main.rs).
//
// Rust tests replaced: a_fight_starts_at_once_and_ends_after_the_hold, a_fight_that_comes_back_restarts_the_hold,
// leaving_the_danger_ends_the_fight_music_at_once, a_fade_stops_at_its_target, the_menu_loop_fades_in_and_toggles_off.
#include <gtest/gtest.h>

#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_module_music/module.hpp"

namespace retreat::modules_music {
namespace {

constexpr std::uint32_t hold = 10;

MusicMood after(const std::vector<Situation>& situations) {
    MoodState state;
    for (const Situation& each : situations) {
        state = next_mood(state, each, hold);
    }
    return state.mood;
}

Situation calm_situation() {
    return Situation::danger(std::nullopt);
}
Situation fight_situation() {
    return Situation::danger(false);
}
Situation boss_situation() {
    return Situation::danger(true);
}

TEST(Mood, AFightStartsAtOnceAndEndsAfterTheHold) {
    const Situation calm = calm_situation();
    const Situation fight = fight_situation();
    const Situation boss = boss_situation();
    EXPECT_EQ(after({calm}), MusicMood::Dungeon);
    EXPECT_EQ(after({calm, fight}), MusicMood::Combat);
    EXPECT_EQ(after({fight, boss}), MusicMood::Boss);
    std::vector<Situation> waiting{fight};
    waiting.insert(waiting.end(), hold - 1, calm);
    EXPECT_EQ(after(waiting), MusicMood::Combat) << "still held";
    waiting.push_back(calm);
    EXPECT_EQ(after(waiting), MusicMood::Dungeon);
}

TEST(Mood, AFightThatComesBackRestartsTheHold) {
    const Situation calm = calm_situation();
    const Situation fight = fight_situation();
    const Situation boss = boss_situation();
    std::vector<Situation> run{boss};
    run.insert(run.end(), hold - 1, calm);
    run.push_back(boss);
    run.insert(run.end(), hold - 1, fight);
    EXPECT_EQ(after(run), MusicMood::Boss);
    run.push_back(fight);
    EXPECT_EQ(after(run), MusicMood::Combat);
}

TEST(Mood, LeavingTheDangerEndsTheFightMusicAtOnce) {
    const Situation boss = boss_situation();
    EXPECT_EQ(after({boss, Situation::safe_area()}), MusicMood::Safe);
    EXPECT_EQ(after({boss, Situation::no_character()}), MusicMood::Menu);
}

// The Rust build compared the distance. Here it rounds down onto the radius while its square rounds above the radius
// squared: inside.
TEST(Radius, AFightExactlyOnTheBoundaryCounts) {
    const coresdk_math::Vec3 here{0.0F, 0.0F, 0.0F};
    const coresdk_math::Vec3 there{13.699997901916504F, 0.0F, 0.0078125F};
    EXPECT_GT(coresdk_math::length_squared(there), 13.7F * 13.7F) << "the squares alone would say outside";
    EXPECT_TRUE(within_radius(here, there, 13.7F));
    EXPECT_FALSE(within_radius(here, coresdk_math::Vec3{13.8F, 0.0F, 0.0F}, 13.7F));
}

TEST(Fade, StopsAtItsTarget) {
    EXPECT_EQ(fade_towards(0.0F, 1.0F, 0.4F), 0.4F);
    EXPECT_EQ(fade_towards(0.8F, 1.0F, 0.4F), 1.0F);
    EXPECT_EQ(fade_towards(0.2F, 0.0F, 0.4F), 0.0F);
}

class MusicApp {
public:
    MusicApp() {
        MusicConfig config;
        config.menu = gameplay_api::SoundCue{.path = "music/city.wav", .volume = 0.5F};
        config.fade_seconds = 0.1F;
        app.insert_resource(config);
        install_music(app);
        EXPECT_TRUE(app.finish().has_value());
    }

    void run(int ticks) {
        for (int i = 0; i < ticks; ++i) {
            app.run_fixed_tick();
        }
    }

    // (name, volume, looping) of every loop.
    [[nodiscard]] std::vector<std::tuple<std::string, float, bool>> loops() {
        std::vector<std::tuple<std::string, float, bool>> found;
        app.world().for_each_named_in_name_order<const engine_api::SoundPlayback>(
            [&](engine_api::Entity entity, const engine_api::SoundPlayback& sound) {
                found.emplace_back(std::string(app.world().name_of(entity).value_or("")), sound.volume, sound.looping);
            });
        return found;
    }

    [[nodiscard]] std::string error_of(const std::string& line) {
        const auto result = engine_api::run_command_line(app.world(), line);
        return result ? std::string{} : result.error().message;
    }

    engine_api::App app;
};

TEST(Music, TheMenuLoopFadesInAndTogglesOff) {
    MusicApp game;
    game.run(30);
    ASSERT_EQ(game.loops().size(), 1U);
    EXPECT_EQ(game.loops()[0], std::make_tuple(std::string("music/city"), 0.5F, true));
    EXPECT_EQ(game.error_of("music.volume 0.5"), "");
    game.run(1);
    EXPECT_EQ(std::get<1>(game.loops()[0]), 0.25F);
    EXPECT_EQ(game.error_of("music.toggle"), "");
    game.run(1);
    EXPECT_EQ(std::get<1>(game.loops()[0]), 0.0F);
    EXPECT_EQ(game.error_of("assert.music menu"), "");
    EXPECT_NE(game.error_of("assert.music boss"), "");
    EXPECT_NE(game.error_of("assert.music loud"), "");
    EXPECT_NE(game.error_of("music.volume 2"), "");
}

TEST(Config, ATooLoudCueNamesItsField) {
    MusicConfig config;
    config.boss = gameplay_api::SoundCue{.path = "music/boss.wav", .volume = 99.0F};
    EXPECT_FALSE(config.validate().has_value());
}

}  // namespace
}  // namespace retreat::modules_music
