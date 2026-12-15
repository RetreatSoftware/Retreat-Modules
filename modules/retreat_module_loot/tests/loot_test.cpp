// The loot alone: only the engine API and the contract. Grants are read as the inventory would. Replaces every test of
// crates/retreat_module_loot/tests/loot/main.rs: walking_over_a_pickup_takes_it_and_it_comes_back,
// it_stays_for_whoever_cannot_use_it_is_dead_far_or_on_another_level, a_finished_match_and_a_client_take_nothing,
// a_drop_gives_what_fits_keeps_the_rest_and_ends, a_new_match_fills_the_spots_and_removes_the_drops,
// a_pickup_is_drawn_while_it_is_there, contents_the_catalog_does_not_know_are_refused_at_startup,
// the_tick_of_a_respawn_takes_nothing_where_the_player_died, a_pickup_is_recorded_on_its_taker_and_heard_once.
#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_gameplay_api/damage.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/match_state.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_module_loot/config.hpp"
#include "retreat_module_loot/module.hpp"
#include "retreat_module_loot/state.hpp"

namespace retreat::modules_loot {
namespace {

namespace api = engine_api;
using gameplay_api::PlayerId;
using gameplay_api::Vec3;
using Grant = std::tuple<std::uint32_t, std::string, std::uint32_t>;

gameplay_api::ItemCatalog catalog() {
    return gameplay_api::ItemCatalog{
        .items = {
            {.id = {.value = "kit"}, .name = "Health kit", .kind = gameplay_api::ItemKind::heal(50), .max_count = 3},
            {.id = {.value = "rockets"},
             .name = "Rockets",
             .kind = gameplay_api::ItemKind::ammo(gameplay_api::WeaponKind::Launcher),
             .max_count = 8}}};
}

LootConfig config() {
    LootConfig made;
    made.kinds = {PickupKind{.kind = "health",
                             .contents = {{{.value = "kit"}, 1}},
                             .respawn_seconds = 1.0F,
                             .look = {.color = {0.1F, 0.9F, 0.2F}, .size = {0.4F, 0.4F, 0.4F}},
                             .sound = gameplay_api::SoundCue{.path = "sounds/kit.wav", .volume = 0.5F}}};
    made.drop_seconds = 2.0F;
    return made;
}

// GrantRequested is written and cleared within a tick, so a system keeps it.
struct Granted {
    std::vector<Grant> grants;
};

void keep_grants(api::World& world) {
    for (const auto& grant : gameplay_api::read_messages<gameplay_api::GrantRequested>(world)) {
        world.resource<Granted>().grants.emplace_back(grant.player.value, grant.item.value, grant.count);
    }
}

// A health spot at the origin and a spot of a kind the config does not know.
struct Game {
    api::App app;

    Game() {
        world().insert_resource(catalog());
        world().insert_resource(config());
        world().insert_resource(Granted{});
        install_loot(app);
        app.add_system(api::Schedule::FixedUpdate, api::system_desc("test.keep_grants", &keep_grants, {}, {},
                                                                    {std::string(gameplay_api::gameplay_items_set)}));
        EXPECT_TRUE(app.finish().has_value());
        world().resource<gameplay_api::PickupSpots>().spots = {
            {.name = "first", .kind = "health", .feet = {0.0F, 0.0F, 0.0F}},
            {.name = "other", .kind = "unknown", .feet = {20.0F, 0.0F, 0.0F}}};
        ticks(1);
    }

    [[nodiscard]] api::World& world() {
        return app.world();
    }
    [[nodiscard]] bool run(const std::string& line) {
        return api::run_command_line(world(), line).has_value();
    }
    void ok(const std::string& line) {
        const auto result = api::run_command_line(world(), line);
        EXPECT_TRUE(result.has_value()) << line << ": " << (result ? std::string() : result.error().message);
    }
    void ticks(int count) {
        for (int tick = 0; tick < count; ++tick) {
            app.run_fixed_tick();
        }
    }
    std::vector<Grant> grants() {
        return std::exchange(world().resource<Granted>().grants, {});
    }
    api::Entity player(std::uint32_t id, Vec3 feet) {
        const auto entity = world().spawn_named(gameplay_api::player_entity_name(PlayerId{.value = id}));
        EXPECT_TRUE(entity.has_value());
        const api::Entity made = entity.value_or(api::Entity{});
        world().add<PlayerId>(made, PlayerId{.value = id});
        world().add<gameplay_api::Health>(made, gameplay_api::Health::full(100));
        world().add<gameplay_api::Inventory>(made, gameplay_api::Inventory(4));
        world().add<api::Transform>(
            made, api::Transform{.translation = world().resource<gameplay_api::CharacterSize>().center(feet)});
        return made;
    }
    void lose(std::uint32_t id, std::vector<gameplay_api::ItemStack> items) {
        gameplay_api::write_message(
            world(),
            gameplay_api::ItemsLost{.player = {.value = id},
                                    .items = std::move(items),
                                    .at = world().resource<gameplay_api::CharacterSize>().center({0.0F, 0.0F, 5.0F})});
    }
};

TEST(Loot, WalkingOverAPickupTakesItAndItComesBack) {
    Game game;
    game.ok("assert.loot_available first true");
    EXPECT_FALSE(game.run("assert.loot_available other true"));
    game.player(2, {0.5F, 0.0F, 0.0F});
    game.player(1, {-0.5F, 0.0F, 0.0F});
    game.ticks(1);
    EXPECT_EQ(game.grants(), (std::vector<Grant>{{1, "kit", 1}})) << "one, the first id";
    game.ok("assert.loot_available first false");
    game.ticks(63);
    EXPECT_TRUE(game.grants().empty());
    game.ticks(1);
    EXPECT_EQ(game.grants().size(), 1U) << "back after a second, taken at once";
}

TEST(Loot, ItStaysForWhoeverCannotUseItIsDeadFarOrOnAnotherLevel) {
    Game game;
    const api::Entity full = game.player(1, {0.0F, 0.0F, 0.0F});
    game.world().get<gameplay_api::Inventory>(full).add(catalog().items[0], 3);
    const api::Entity dead = game.player(2, {0.0F, 0.0F, 0.0F});
    game.world().get<gameplay_api::Health>(dead).apply_damage(100);
    game.player(3, {1.2F, 0.0F, 0.0F});
    game.player(4, {0.0F, 2.0F, 0.0F});
    game.ticks(3);
    EXPECT_TRUE(game.grants().empty());
    game.ok("assert.loot_available first true");
}

TEST(Loot, AFinishedMatchAndAClientTakeNothing) {
    Game game;
    game.player(1, {0.0F, 0.0F, 0.0F});
    const auto match = game.world().spawn_named("match");
    ASSERT_TRUE(match.has_value());
    const api::Entity finished = match.value_or(api::Entity{});
    game.world().add<gameplay_api::MatchState>(
        finished, gameplay_api::MatchState{.phase = gameplay_api::MatchPhase::finished(std::nullopt, 10)});
    game.ticks(2);
    EXPECT_TRUE(game.grants().empty());
    game.world().despawn(finished);
    game.world().resource<api::NetLocalClient>().client_id = 1;
    game.ticks(2);
    EXPECT_TRUE(game.grants().empty());
}

TEST(Loot, ADropGivesWhatFitsKeepsTheRestAndEnds) {
    Game game;
    game.lose(7, {{.item = {.value = "rockets"}, .count = 12}, {.item = {.value = "kit"}, .count = 2}});
    game.ticks(1);
    game.ok("assert.loot_drops 1");
    const api::Entity taker = game.player(1, {0.0F, 0.0F, 5.0F});
    game.ticks(1);
    EXPECT_EQ(game.grants(), (std::vector<Grant>{{1, "rockets", 8}, {1, "kit", 2}}));
    game.ok("assert.loot_drops 1");
    // The grants are read by nobody here, so the player could take again: it leaves first.
    game.world().get<api::Transform>(taker).translation.x += 30.0F;
    game.ticks(128);
    game.ok("assert.loot_drops 0");
}

TEST(Loot, ANewMatchFillsTheSpotsAndRemovesTheDrops) {
    Game game;
    game.player(1, {0.0F, 0.0F, 0.0F});
    game.ticks(1);
    game.lose(1, {{.item = {.value = "kit"}, .count = 1}});
    game.ticks(1);
    game.ok("assert.loot_drops 1");
    gameplay_api::write_message(game.world(), gameplay_api::MatchRestarted{});
    game.ticks(1);
    game.ok("assert.loot_available first true");
    game.ok("assert.loot_drops 0");
    // Exactly the dropped one is removed; no spot's pickup is.
    std::size_t removed = 0;
    game.world().for_each_named_in_name_order<const Pickup>([&](api::Entity entity, const Pickup&) {
        removed += game.world().has<api::RemoveNetEntity>(entity) ? 1U : 0U;
    });
    EXPECT_EQ(removed, 1U);
}

TEST(Loot, APickupIsDrawnWhileItIsThere) {
    Game game;
    game.app.run_schedule(api::Schedule::Update);
    const auto first = game.world().find_by_name("pickup/first");
    ASSERT_TRUE(first.has_value());
    const api::Entity pickup = first.value_or(api::Entity{});
    EXPECT_TRUE(game.world().has<api::BoxVisual>(pickup));
    EXPECT_FALSE(game.world().has<api::HideVisuals>(pickup));
    // The spot of a kind the game does not know draws nothing.
    std::size_t boxes = 0;
    game.world().for_each_named_in_name_order<const api::BoxVisual>(
        [&boxes](api::Entity, const api::BoxVisual&) { ++boxes; });
    EXPECT_EQ(boxes, 1U);
    game.player(1, {0.0F, 0.0F, 0.0F});
    game.ticks(1);
    game.app.run_schedule(api::Schedule::Update);
    EXPECT_TRUE(game.world().has<api::HideVisuals>(pickup));
}

TEST(Loot, ContentsTheCatalogDoesNotKnowAreRefusedAtStartup) {
    api::App app;
    app.world().insert_resource(config());
    try {
        install_loot(app);
        ADD_FAILURE() << "the contents were accepted";
    } catch (const api::FatalError& error) {
        EXPECT_NE(std::string(error.what()).find("no item"), std::string::npos) << error.what();
    }
}

TEST(Loot, TheTickOfARespawnTakesNothingWhereThePlayerDied) {
    Game game;
    game.player(1, {0.0F, 0.0F, 0.0F});
    gameplay_api::write_message(game.world(), gameplay_api::PlayerRespawned{.player = {.value = 1}, .spawn = {}});
    game.ticks(1);
    EXPECT_TRUE(game.grants().empty());
}

TEST(Loot, APickupIsRecordedOnItsTakerAndHeardOnce) {
    Game game;
    const api::Entity taker = game.player(1, {9.0F, 0.0F, 0.0F});
    game.ticks(2);
    game.world().get<api::Transform>(taker).translation =
        game.world().resource<gameplay_api::CharacterSize>().center({0.0F, 0.0F, 0.0F});
    game.ticks(3);
    const auto& record = game.world().get<gameplay_api::LastPickup>(taker);
    EXPECT_EQ(record.count, 1U);
    EXPECT_EQ(record.kind, std::optional<std::string>("health"));
    ASSERT_FALSE(record.items.empty());
    EXPECT_EQ(record.items[0].item.value, "kit");
    std::vector<std::string> heard;
    for (const auto& event : game.world().resource<api::SoundEvents>().requests) {
        heard.push_back(event.id);
    }
    EXPECT_EQ(heard, (std::vector<std::string>{"loot/1/1"}));
}

}  // namespace
}  // namespace retreat::modules_loot
