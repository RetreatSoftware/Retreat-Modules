#include <gtest/gtest.h>

#include <cstdint>
#include <string>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_store/save_store.hpp"
#include "retreat_module_highscore/module.hpp"

// Replaces the Rust tests of crates/retreat_module_highscore (src/lib.rs and tests/).
namespace retreat::modules_highscore {
namespace {

engine_store::Json json(const char* text) {
    return engine_store::parse_json_text(text).value_or(engine_store::Json{});
}

bool has(const std::string& error, const char* part) {
    return error.find(part) != std::string::npos;
}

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
        world().insert_resource(engine_store::SaveStore::in_memory());
        install_highscore(app);
    }
    engine_store::SaveStore& store() {
        return world().resource<engine_store::SaveStore>();
    }
    void save(std::uint32_t version, const char* data) {
        EXPECT_TRUE(store().save(highscore_module_id, version, json(data)).has_value());
    }
    Score score() {
        return world().resource<Score>();
    }
};

TEST(Highscore, CurrentDataRoundTrips) {
    const Score score{.current = 40, .best = 90};
    EXPECT_EQ(migrate(data_version, score_to_data(score)).value_or(Score{}), score);
}

TEST(Highscore, VersionOneDataIsMigratedWithBestEqualToPoints) {
    EXPECT_EQ(migrate(1, json(R"({"points": 75})")).value_or(Score{}), (Score{.current = 75, .best = 75}));
}

TEST(Highscore, BadDataAndUnknownVersionsSayWhatIsWrong) {
    const auto why = [](std::uint32_t version, const char* data) {
        const auto result = migrate(version, json(data));
        return result.has_value() ? std::string() : result.error();
    };
    EXPECT_TRUE(has(why(2, R"({"score": 1})"), "no whole number `best`"));
    EXPECT_TRUE(has(why(1, R"({"score": 1})"), "no whole number `points`"));
    EXPECT_TRUE(has(why(0, "{}"), "no data version 0"));
}

TEST(Highscore, AddRaisesTheScoreAndTheBestAndResetKeepsTheBest) {
    Harness game;
    EXPECT_EQ(game.run("score.add 30"), "");
    EXPECT_EQ(game.run("score.add 12"), "");
    EXPECT_EQ(game.score(), (Score{.current = 42, .best = 42}));
    EXPECT_EQ(game.run("score.reset"), "");
    EXPECT_EQ(game.run("score.add 5"), "");
    EXPECT_EQ(game.score(), (Score{.current = 5, .best = 42}));
}

TEST(Highscore, SaveThenLoadRestoresTheScoreInANewRun) {
    Harness first;
    EXPECT_EQ(first.run("score.add 77"), "");
    EXPECT_EQ(first.run("score.save"), "");
    const auto loaded = first.store().load(highscore_module_id);
    ASSERT_TRUE(loaded.has_value());
    const auto saved = loaded.value_or(std::nullopt).value_or(engine_store::SavedData{});
    EXPECT_EQ(saved.version, data_version);
    EXPECT_TRUE(engine_store::json_equal(saved.data, json(R"({"score": 77, "best": 77})")));

    // A "new run": a fresh app whose store holds the saved document.
    Harness second;
    EXPECT_TRUE(second.store().save(highscore_module_id, saved.version, saved.data).has_value());
    EXPECT_EQ(second.run("score.load"), "");
    EXPECT_EQ(second.score(), (Score{.current = 77, .best = 77}));
}

TEST(Highscore, LoadingWithNoSaveKeepsTheScore) {
    Harness game;
    EXPECT_EQ(game.run("score.add 3"), "");
    EXPECT_EQ(game.run("score.load"), "");
    EXPECT_EQ(game.score().current, 3U);
}

TEST(Highscore, AnOlderSaveIsMigratedAndANewerOneIsRefused) {
    Harness game;
    game.save(1, R"({"points": 55})");
    EXPECT_EQ(game.run("score.load"), "");
    EXPECT_EQ(game.score(), (Score{.current = 55, .best = 55}));
    game.save(data_version + 1, "{}");
    EXPECT_TRUE(has(game.run("score.load"), "version 3, but this module reads up to 2"));
}

TEST(Highscore, ADamagedSaveIsReportedWithTheFix) {
    Harness game;
    game.save(data_version, R"({"score": "many"})");
    const std::string error = game.run("score.load");
    EXPECT_TRUE(has(error, "no whole number `score`")) << error;
    EXPECT_TRUE(has(error, "save.delete highscore")) << error;
}

TEST(Highscore, ErrorsNameTheCommandAndTheLimit) {
    Harness game;
    EXPECT_TRUE(has(game.run("score.add 2000000"), "<points> must be from 0 to 1000000"));
    EXPECT_TRUE(has(game.run("score.add -1"), "usage: score.add <points>"));
}

}  // namespace
}  // namespace retreat::modules_highscore
