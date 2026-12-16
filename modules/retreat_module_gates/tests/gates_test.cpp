// Gates with only the engine API and the contract: the first gate, spawning into free slots at free spots, the shown
// rank, clearing by a boss, closing (everyone inside to the city, the dungeon reset) and the rank text near a gate.
//
// Replaces the Rust tests of crates/retreat_module_gates:
//   tests/gates/main.rs: the_first_gate_opens_when_the_map_is_there_at_its_spot_with_its_true_rank,
//     a_gate_appears_every_period_into_a_free_slot_at_a_free_spot_until_all_slots_are_used,
//     a_misjudged_gate_shows_one_rank_below_its_true_rank,
//     at_the_end_of_its_life_everyone_inside_goes_to_the_city_and_the_dungeon_is_reset,
//     a_defeated_boss_clears_its_gate_which_closes_soon_after_and_tells_the_dungeon,
//     this_machines_character_reads_the_rank_near_a_gate_and_nothing_far_away, commands_name_what_is_wrong,
//     every_slot_without_an_open_gate_is_published_as_closed.
//   src/lib.rs: a_misjudged_gate_shows_one_rank_weaker_except_e,
//   the_rank_text_names_the_rank_and_whether_it_is_cleared,
//     the_default_colors_differ_per_rank, problems_name_duplicates_and_a_bad_first_gate.
//   src/looks.rs: the_nearest_gate_within_reach_names_its_rank.
#include <gtest/gtest.h>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include "harness.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/ui_grid.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/schedule.hpp"

namespace retreat::modules_gates {
namespace {

namespace api = engine_api;
using gameplay_api::GateRank;
using testing::ticks_per_second;

struct Resets {
    std::vector<std::string> areas;
};

void collect_resets(api::World& world) {
    for (const auto& reset : gameplay_api::read_messages<gameplay_api::DungeonReset>(world)) {
        world.resource<Resets>().areas.push_back(reset.area.value);
    }
}

struct Seen {
    std::string dungeon;
    GateRank shown;
    bool cleared;
    Vec3 at;
    GateRank true_rank;
};

class GateApp {
public:
    explicit GateApp(const GatesConfig& config = testing::test_config()) {
        app.insert_resource(api::SimulationRng::from_seed(7));
        app.insert_resource(config);
        install_gates(app);
        app.world().init_resource<Resets>();
        app.add_system(api::Schedule::FixedUpdate, api::system_desc("test.collect_resets", &collect_resets, {}, {},
                                                                    {std::string(gameplay_api::gameplay_restart_set)}));
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value());
        testing::insert_map(app.world());
    }

    void tick() {
        app.run_fixed_tick();
    }
    void ticks(int count) {
        for (int i = 0; i < count; ++i) {
            tick();
        }
    }
    void update() {
        app.run_schedule(api::Schedule::Update);
    }
    [[nodiscard]] std::string run(const std::string& line) {
        const auto result = api::run_command_line(app.world(), line);
        return result ? std::string{} : result.error().message;
    }
    void ok(const std::string& line) {
        EXPECT_EQ(run(line), "") << line;
    }
    void fails(const std::string& line, const std::string& part) {
        const std::string error = run(line);
        EXPECT_NE(error.find(part), std::string::npos) << line << ": `" << error << "`";
    }
    // The open gates, by dungeon.
    [[nodiscard]] std::vector<Seen> gates() {
        std::vector<Seen> found;
        for (const auto& open : open_gates(app.world())) {
            const auto& gate = app.world().get<gameplay_api::EntryGate>(open.entity);
            found.push_back({.dungeon = gate.dungeon.value,
                             .shown = gate.shown_rank,
                             .cleared = gate.cleared,
                             .at = app.world().get<api::NetPose>(open.entity).translation,
                             .true_rank = open.life.true_rank});
        }
        std::ranges::stable_sort(found, {}, &Seen::dungeon);
        return found;
    }
    api::Entity character(std::uint32_t id, Vec3 feet, const std::string& area) {
        const api::Entity body = app.world().spawn_named("body_" + std::to_string(id)).value_or(api::Entity{});
        app.world().add<gameplay_api::PlayerId>(body, gameplay_api::PlayerId{.value = id});
        app.world().add<api::Transform>(body, api::Transform{.translation = {feet.x, feet.y + 0.9F, feet.z}});
        app.world().add<gameplay_api::InArea>(body, gameplay_api::InArea{.area = {area}});
        app.world().add<gameplay_api::LookAngles>(body);
        return body;
    }
    [[nodiscard]] std::vector<std::string> closed() {
        std::vector<std::string> names;
        for (const auto& area : app.world().resource<gameplay_api::ClosedDungeons>().areas) {
            names.push_back(area.value);
        }
        return names;
    }

    api::App app;
};

TEST(Gates, TheFirstGateOpensWhenTheMapIsThereAtItsSpotWithItsTrueRank) {
    GateApp game;
    game.app.world().insert_resource(gameplay_api::MapAreas{});
    game.tick();
    game.ok("assert.gates 0");
    game.app.world().insert_resource(testing::test_areas());
    game.tick();
    game.ok("assert.gates 1");
    game.ok("assert.gate dungeon_e open");
    game.ok("assert.gate dungeon_d closed");
    const auto open = game.gates();
    ASSERT_EQ(open.size(), 1U);
    EXPECT_EQ(open[0].shown, GateRank::E);
    EXPECT_EQ(open[0].true_rank, GateRank::E);
    EXPECT_FALSE(open[0].cleared);
    EXPECT_EQ(open[0].at, (Vec3{0.0F, 0.0F, -20.0F}));
    EXPECT_TRUE(game.app.world().find_by_name("gate_1").has_value());
}

TEST(Gates, AGateAppearsEveryPeriodIntoAFreeSlotAtAFreeSpotUntilAllSlotsAreUsed) {
    GateApp game;
    game.tick();
    game.ticks(ticks_per_second);
    const auto open = game.gates();
    ASSERT_EQ(open.size(), 2U);
    EXPECT_EQ(open[0].dungeon, "dungeon_d");
    EXPECT_EQ(open[0].shown, GateRank::D) << "never misjudged with misjudge_one_in 0";
    EXPECT_FALSE(open[0].at == open[1].at) << "two spots";
    game.ticks(3 * ticks_per_second);
    EXPECT_EQ(game.gates().size(), 2U);
    game.fails("gates.open dungeon_d east", "already open");
}

TEST(Gates, AMisjudgedGateShowsOneRankBelowItsTrueRank) {
    auto config = testing::test_config();
    config.misjudge_one_in = 1;
    config.first_gate.reset();
    GateApp game(config);
    game.tick();
    game.ok("gates.open dungeon_d south C");
    game.ok("gates.close dungeon_d");
    game.tick();
    game.ok("assert.gates 0");
    game.ok("gates.spawn_now");
    game.ok("gates.spawn_now");
    const auto open = game.gates();
    ASSERT_EQ(open.size(), 2U);
    EXPECT_EQ(open[0].shown, GateRank::E);
    EXPECT_EQ(open[0].true_rank, GateRank::D);
    EXPECT_EQ(open[1].shown, GateRank::E);
    EXPECT_EQ(open[1].true_rank, GateRank::E) << "an E gate is always right";
}

TEST(Gates, AtTheEndOfItsLifeEveryoneInsideGoesToTheCityAndTheDungeonIsReset) {
    auto config = testing::test_config();
    config.spawn_every_seconds = 1000.0F;
    GateApp game(config);
    game.tick();
    const auto inside = game.character(0, {500.0F, 0.0F, 0.0F}, "dungeon_e");
    const auto other = game.character(1, {700.0F, 0.0F, 0.0F}, "dungeon_d");
    game.ticks(10 * ticks_per_second - 2);
    game.ok("assert.gate dungeon_e open");
    EXPECT_TRUE(game.app.world().resource<Resets>().areas.empty());
    game.tick();
    game.ok("assert.gate dungeon_e closed");
    const auto* teleport = game.app.world().try_get<const api::PhysicsTeleport>(inside);
    ASSERT_NE(teleport, nullptr) << "sent to the city's arrival point";
    EXPECT_EQ(teleport->position, (Vec3{0.0F, 0.9F, 8.0F}));
    EXPECT_EQ(game.app.world().get<gameplay_api::InArea>(inside).area.value, "city");
    EXPECT_FALSE(game.app.world().has<api::PhysicsTeleport>(other));
    EXPECT_EQ(game.app.world().resource<Resets>().areas, std::vector<std::string>{"dungeon_e"});
}

TEST(Gates, ADefeatedBossClearsItsGateWhichClosesSoonAfterAndTellsTheDungeon) {
    auto config = testing::test_config();
    config.spawn_every_seconds = 1000.0F;
    GateApp game(config);
    game.tick();
    gameplay_api::write_message(game.app.world(),
                                gameplay_api::BossDefeated{.area = {"dungeon_e"}, .feet = {520.0F, 0.0F, 5.0F}});
    game.tick();
    game.ok("assert.gate dungeon_e cleared");
    std::vector<std::string> texts;
    game.app.world().for_each_unordered<const gameplay_api::Announcement>(
        [&](api::Entity, const gameplay_api::Announcement& announcement) { texts.push_back(announcement.text); });
    ASSERT_EQ(texts, std::vector<std::string>{"Boss down: gate closes in 1 min"});
    EXPECT_LE(api::ui_text_width(texts[0], 18.0F), api::hud_text_width);
    game.ticks(2 * ticks_per_second - 1);
    game.ok("assert.gate dungeon_e cleared");
    game.tick();
    game.ok("assert.gate dungeon_e closed");
}

TEST(Gates, ThisMachinesCharacterReadsTheRankNearAGateAndNothingFarAway) {
    GateApp game;
    game.app.world().insert_resource(gameplay_api::SoloPlayer{.player = gameplay_api::PlayerId{.value = 0}});
    game.tick();
    game.ok("gates.open dungeon_d south");
    const auto body = game.character(0, {0.0F, 0.0F, -14.0F}, "city");
    game.app.world().add<gameplay_api::PlayingCharacter>(
        body, gameplay_api::PlayingCharacter{.id = {"ada-1"}, .name = "Ada", .account = {"ada"}});
    game.update();
    game.ok("assert.gate_rank_text Rank E gate");
    game.app.world().add<api::Transform>(body, api::Transform{.translation = {12.0F, 0.9F, -19.0F}});
    game.update();
    game.ok("assert.gate_rank_text Rank D gate");
    game.app.world().add<api::Transform>(body, api::Transform{.translation = {0.0F, 0.9F, 30.0F}});
    game.update();
    game.ok("assert.gate_rank_text none");
    EXPECT_FALSE(game.app.world().resource<api::UiHud>().widget("gate_rank_text")->visible);
}

TEST(Gates, CommandsNameWhatIsWrong) {
    GateApp game;
    game.tick();
    game.fails("gates.open nowhere north", "no gate slot `nowhere`");
    game.fails("gates.open dungeon_d moon", "no gate spot `moon`");
    game.fails("gates.open dungeon_d south Z", "not a rank");
    game.fails("gates.open dungeon_d north", "already stands at spot");
    game.fails("gates.close dungeon_d", "no gate into `dungeon_d`");
    game.fails("assert.gate dungeon_e gone", "not a gate state");
}

TEST(Gates, EverySlotWithoutAnOpenGateIsPublishedAsClosed) {
    auto config = testing::test_config();
    config.spawn_every_seconds = 1000.0F;
    GateApp game(config);
    const std::vector<std::string> both{"dungeon_d", "dungeon_e"};
    EXPECT_EQ(game.closed(), both) << "closed before any tick";
    game.tick();
    EXPECT_EQ(game.closed(), std::vector<std::string>{"dungeon_d"}) << "the first gate opened dungeon_e";
    game.ok("gates.close dungeon_e");
    game.tick();
    EXPECT_EQ(game.closed(), both);
}

TEST(Gates, AMisjudgedGateShowsOneRankWeakerExceptE) {
    EXPECT_EQ(shown_rank(GateRank::S, true), GateRank::A);
    EXPECT_EQ(shown_rank(GateRank::D, true), GateRank::E);
    EXPECT_EQ(shown_rank(GateRank::E, true), GateRank::E);
    EXPECT_EQ(shown_rank(GateRank::C, false), GateRank::C);
}

TEST(Gates, TheRankTextNamesTheRankAndWhetherItIsCleared) {
    EXPECT_EQ(rank_text(GateRank::C, false), "Rank C gate");
    EXPECT_EQ(rank_text(GateRank::S, true), "Rank S gate (cleared)");
}

TEST(Gates, TheDefaultColorsDifferPerRank) {
    const auto colors = GatesConfig{}.rank_colors;
    for (std::size_t a = 0; a < colors.size(); ++a) {
        for (std::size_t b = a + 1; b < colors.size(); ++b) {
            EXPECT_FALSE(colors.at(a) == colors.at(b)) << a << " and " << b;
        }
    }
}

TEST(Gates, ProblemsNameDuplicatesAndABadFirstGate) {
    GatesConfig config;
    config.slots = {{.dungeon = {"a"}, .rank = GateRank::E}, {.dungeon = {"a"}, .rank = GateRank::D}};
    config.spots = {{.name = "s", .feet = {}}, {.name = "s", .feet = {}}};
    config.first_gate = FirstGate{.dungeon = "b", .spot = "t"};
    config.reach = 0.0F;
    const auto problems = config.problems();
    const std::vector<std::string> expected{"dungeon `a` is listed twice in GatesConfig::slots",
                                            "gate spot `s` is listed twice in GatesConfig::spots",
                                            "GatesConfig::reach must be more than 0, got 0",
                                            "GatesConfig::first_gate names dungeon `b`, which is not in `slots`",
                                            "GatesConfig::first_gate names spot `t`, which is not in `spots`"};
    EXPECT_EQ(problems, expected);
    EXPECT_TRUE(GatesConfig{}.problems().empty());
}

TEST(Gates, TheNearestGateWithinReachNamesItsRank) {
    const auto gate = [](GateRank rank) {
        return gameplay_api::EntryGate{.dungeon = {"d"}, .shown_rank = rank, .reach = 2.0F, .cleared = false};
    };
    const std::vector<SeenGate> seen{{.at = {5.0F, 0.0F, 0.0F}, .gate = gate(GateRank::B)},
                                     {.at = {2.0F, 9.0F, 0.0F}, .gate = gate(GateRank::D)}};
    EXPECT_EQ(nearest_gate_text({}, 8.0F, seen), "Rank D gate");
    EXPECT_EQ(nearest_gate_text({}, 1.0F, seen), std::nullopt);
}

}  // namespace
}  // namespace retreat::modules_gates
