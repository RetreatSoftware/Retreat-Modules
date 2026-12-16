// Hits, blocks and deaths are heard once each, from the synced counts (crawler phase 6). Replaces
// tests/crawler_health/sounds.rs, one test each: hits_blocks_and_deaths_are_heard_once_each,
// another_players_death_is_heard_where_it_happened, the_default_config_is_silent,
// a_too_loud_cue_names_its_field, a_player_kill_is_heard_from_the_killer_and_by_the_victim_itself.
#include <string>
#include <tuple>

#include "harness.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/retired.hpp"

namespace retreat::modules_crawler_health::testing {
namespace {

using gameplay_api::Guard;
using gameplay_api::SoundCue;
using gameplay_api::Vitals;

CrawlerHealthConfig cues() {
    return CrawlerHealthConfig{.hit_sound = SoundCue{.path = "sounds/hit.wav", .volume = 0.5F},
                               .block_sound = SoundCue{.path = "sounds/block.wav", .volume = 0.5F},
                               .death_sound = SoundCue{.path = "sounds/death.wav", .volume = 0.5F}};
}

struct Heard {
    std::string id;
    std::string path;
    std::optional<Vec3> at;
    bool operator==(const Heard&) const = default;
};

// The ids, files and places asked for since the last call.
std::vector<Heard> heard(CrawlerApp& app) {
    auto& requests = app.app.world().resource<engine_api::SoundEvents>().requests;
    std::vector<Heard> out;
    out.reserve(requests.size());
    for (const auto& event : requests) {
        out.push_back(Heard{.id = event.id,
                            .path = event.path,
                            .at = event.at ? std::optional<Vec3>(event.at->position) : std::nullopt});
    }
    requests.clear();
    return out;
}

TEST(CrawlerHealthSounds, HitsBlocksAndDeathsAreHeardOnceEach) {
    CrawlerApp app(cues());
    const Entity ada = app.player("ada", 500.0F);
    const Entity rat = app.monster("rat", 502.0F);
    app.tick();
    app.tick();
    EXPECT_TRUE(heard(app).empty()) << "nothing happened yet";

    app.hit(ada, rat, 10, Vec3{500.0F, 1.0F, 2.0F});
    const std::optional<Vec3> ada_at = Vec3{500.0F, 1.0F, 0.0F};
    EXPECT_EQ(heard(app), (std::vector<Heard>{{"hit/ada/1", "sounds/hit.wav", ada_at}}));
    app.tick();
    EXPECT_TRUE(heard(app).empty()) << "a hit is heard once";

    app.app.world().add<Guard>(ada, Guard{.raised = true, .arc_degrees = 120.0F, .stamina_per_block = 10});
    app.app.world().add<Vitals>(ada, Vitals::full(50, 0));
    app.hit(ada, rat, 10, Vec3{500.0F, 1.0F, -2.0F});
    EXPECT_EQ(heard(app), (std::vector<Heard>{{"block/ada/1", "sounds/block.wav", ada_at}}))
        << "a blocked hit is a block, not a hit";

    // The rat leaves in the tick it dies, so its death is heard from its killer, at the rat.
    app.hit(rat, ada, 100, Vec3{});
    EXPECT_EQ(heard(app),
              (std::vector<Heard>{{"kill/ada/1", "sounds/death.wav", std::optional<Vec3>(Vec3{502.0F, 1.0F, 0.0F})}}));

    // This machine's own death is heard everywhere (guard down: the world's hit comes from the front).
    app.app.world().add<Guard>(ada, Guard{});
    app.ok("crawler_health.hurt ada 500");
    app.tick();
    EXPECT_EQ(heard(app), (std::vector<Heard>{{"death/ada/1", "sounds/death.wav", std::nullopt}}));
    for (int index = 0; index < 10; ++index) {
        app.tick();
    }
    EXPECT_TRUE(heard(app).empty()) << "nothing repeats";
    const auto& counts = app.app.world().get<CombatSoundCounts>(ada);
    EXPECT_EQ(std::tie(counts.hits, counts.blocks, counts.deaths, counts.kills), std::tuple(1U, 1U, 1U, 1U));
}

// An entity that was not seen for some ticks keeps what was heard of it: what happens to it next is heard.
TEST(CrawlerHealthSounds, AHitAfterTheEntityWasNotSeenIsHeard) {
    CrawlerApp app(cues());
    const Entity ada = app.player("ada", 500.0F);
    const Entity rat = app.monster("rat", 502.0F);
    app.tick();
    app.tick();
    app.app.world().add<engine_api::RetiredEntity>(ada);
    app.tick();
    app.app.world().remove<engine_api::RetiredEntity>(ada);
    app.hit(ada, rat, 10, Vec3{500.0F, 1.0F, 2.0F});
    const std::optional<Vec3> ada_at = Vec3{500.0F, 1.0F, 0.0F};
    EXPECT_EQ(heard(app), (std::vector<Heard>{{"hit/ada/1", "sounds/hit.wav", ada_at}}));
}

TEST(CrawlerHealthSounds, AnotherPlayersDeathIsHeardWhereItHappened) {
    CrawlerApp app(cues());
    static_cast<void>(app.player("ada", 500.0F, 0));
    const Entity bob = app.player("bob", 510.0F, 1);
    app.tick();
    app.tick();
    app.ok("crawler_health.hurt bob 500");
    app.tick();
    // Sent home in the same tick: the place of the death is kept.
    app.app.world().get<engine_api::Transform>(bob).translation = Vec3{0.0F, 1.0F, 0.0F};
    app.tick();
    EXPECT_EQ(heard(app),
              (std::vector<Heard>{{"death/bob/1", "sounds/death.wav", std::optional<Vec3>(Vec3{510.0F, 1.0F, 0.0F})}}));
}

TEST(CrawlerHealthSounds, TheDefaultConfigIsSilent) {
    CrawlerApp app;
    const Entity ada = app.player("ada", 500.0F);
    const Entity rat = app.monster("rat", 502.0F);
    app.tick();
    app.hit(ada, rat, 10, Vec3{500.0F, 1.0F, 2.0F});
    app.hit(rat, ada, 100, Vec3{});
    app.ok("crawler_health.hurt ada 500");
    app.tick();
    EXPECT_TRUE(heard(app).empty());
    const auto& counts = app.app.world().get<CombatSoundCounts>(ada);
    EXPECT_EQ(std::tie(counts.hits, counts.kills, counts.deaths), std::tuple(1U, 1U, 1U));
}

TEST(CrawlerHealthSounds, ATooLoudCueNamesItsField) {
    engine_api::App app;
    app.insert_resource(CrawlerHealthConfig{.hit_sound = SoundCue{.path = "sounds/hit.wav", .volume = 99.0F}});
    try {
        install_crawler_health(app);
        FAIL() << "expected a FatalError";
    } catch (const engine_api::FatalError& error) {
        EXPECT_NE(std::string(error.what()).find("invalid CrawlerHealthConfig: hit_sound"), std::string::npos);
    }
}

// A player killed by a player (both in the dungeon): the victim leaves at once, so the others hear it from the killer;
// the victim's own machine hears its own death, once.
TEST(CrawlerHealthSounds, APlayerKillIsHeardFromTheKillerAndByTheVictimItself) {
    struct Machine {
        std::uint32_t local = 0;
        std::string id{};
        std::optional<Vec3> at{};
    };
    const std::optional<Vec3> bob_at = Vec3{501.0F, 1.0F, 0.0F};
    for (const Machine& machine : {Machine{.local = 0, .id = "kill/ada/1", .at = bob_at},
                                   Machine{.local = 1, .id = "death/bob/1", .at = std::nullopt},
                                   Machine{.local = 2, .id = "kill/ada/1", .at = bob_at}}) {
        CrawlerApp app(cues(), machine.local);
        const Entity ada = app.player("ada", 500.0F, 0);
        const Entity bob = app.player("bob", 501.0F, 1);
        app.tick();
        app.tick();
        app.hit(bob, ada, 500, Vec3{500.0F, 1.0F, 0.0F});
        const std::vector<Heard> ids = heard(app);
        ASSERT_EQ(ids.size(), 1U) << "this machine plays player " << machine.local;
        EXPECT_EQ(ids[0].id, machine.id) << "this machine plays player " << machine.local;
        EXPECT_EQ(ids[0].at, machine.at) << "this machine plays player " << machine.local;
    }
}

}  // namespace
}  // namespace retreat::modules_crawler_health::testing
