// Progression with only the engine API and the contract libraries (port of tests/progression/main.rs): experience and
// levels, the class at 10 and its abilities, stats from levels, class, gear and buffs, saving, and the level-up sound.
//
// Rust tests replaced:
//   experience_raises_levels_on_the_curve_up_to_the_highest, a_new_character_is_a_level_one_adventurer_and_levels_with_
//   experience, a_class_is_chosen_at_ten_once_and_brings_its_abilities, gear_and_buffs_add_their_stats,
//   progress_is_saved_and_comes_back, a_level_up_is_heard_once_by_its_player_only, level_ups_are_silent_by_default,
//   a_too_loud_level_up_names_its_field.
#include "retreat_gameplay_api/progression.hpp"

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/stats.hpp"
#include "retreat_module_progression/config.hpp"
#include "retreat_module_progression/module.hpp"
#include "retreat_module_progression/xp.hpp"

namespace retreat::modules_progression {
namespace {

using engine_api::Entity;
using gameplay_api::PlayerId;

gameplay_api::ClassCatalog classes() {
    const auto learn = [](std::uint32_t level, const char* ability, bool enabled) {
        return gameplay_api::ClassAbility{.level = level, .ability = ability, .enabled = enabled};
    };
    return gameplay_api::ClassCatalog{
        .choose_at_level = 10,
        .classes = {gameplay_api::ClassDef{
            .id = "warrior",
            .name = "Warrior",
            .per_level = gameplay_api::Stats(1, 0, 0, 1),
            .abilities = {learn(10, "cleave", true), learn(15, "rally", true), learn(30, "storm", false)}}}};
}

gameplay_api::AbilityCatalog abilities() {
    const auto ability = [](const char* id) {
        return gameplay_api::AbilityDef{
            .id = id, .name = id, .cooldown_seconds = 1.0F, .effect = gameplay_api::AbilityEffect::heal(1)};
    };
    return gameplay_api::AbilityCatalog{.abilities = {ability("cleave"), ability("rally"), ability("storm")}};
}

gameplay_api::PlayingCharacter character() {
    return gameplay_api::PlayingCharacter{.id = {.value = "ada-1"}, .name = "Ada", .account = {.value = "ada"}};
}

class ProgressionApp {
public:
    explicit ProgressionApp(engine_store::RecordStore store = engine_store::RecordStore::in_memory(),
                            const ProgressionConfig& config = {}) {
        app.insert_resource(config);
        app.insert_resource(std::move(store));
        app.insert_resource(classes());
        app.insert_resource(abilities());
        app.insert_resource(gameplay_api::SoloPlayer{.player = PlayerId{.value = 0}});
        install_progression(app);
        EXPECT_TRUE(app.finish().has_value());
    }

    Entity body(const std::string& name = "ada", std::uint32_t id = 0) {
        const Entity entity = app.world().spawn_named(name).value_or(Entity{});
        app.world().add<PlayerId>(entity, PlayerId{.value = id});
        app.world().add<gameplay_api::PlayingCharacter>(
            entity,
            gameplay_api::PlayingCharacter{.id = {.value = name + "-1"}, .name = name, .account = {.value = name}});
        return entity;
    }

    void tick() {
        app.run_fixed_tick();
    }

    [[nodiscard]] std::string error_of(const std::string& line) {
        const auto result = engine_api::run_command_line(app.world(), line);
        return result ? std::string{} : result.error().message;
    }

    // Runs the command and the tick after it.
    void ok(const std::string& line) {
        EXPECT_EQ(error_of(line), "") << line;
        tick();
    }

    // The sound ids asked for since the last call, with whether each is placed in the world.
    [[nodiscard]] std::vector<std::pair<std::string, bool>> heard() {
        auto& sounds = app.world().resource<engine_api::SoundEvents>();
        std::vector<std::pair<std::string, bool>> result;
        result.reserve(sounds.requests.size());
        for (const auto& event : sounds.requests) {
            result.emplace_back(event.id, event.at.has_value());
        }
        sounds.requests.clear();
        return result;
    }

    engine_api::App app;
};

TEST(Xp, ExperienceRaisesLevelsOnTheCurveUpToTheHighest) {
    const XpCurve curve{.first = 40, .per_level = 20};
    gameplay_api::CharacterProgress progress{.level = 1};
    EXPECT_EQ(gain_xp(progress, 39, curve, 60), 0U);
    EXPECT_EQ(gain_xp(progress, 1 + 60 + 5, curve, 60), 2U);
    EXPECT_EQ(progress.level, 3U);
    EXPECT_EQ(progress.xp, 5U);
    EXPECT_EQ(progress.xp_to_next, 80U);
    gameplay_api::CharacterProgress top{.level = 59};
    static_cast<void>(gain_xp(top, 1'000'000, curve, 60));
    EXPECT_EQ(top.level, 60U);
    EXPECT_EQ(top.xp, 0U);
    EXPECT_EQ(top.xp_to_next, 0U);
}

TEST(Progression, ANewCharacterIsALevelOneAdventurerAndLevelsWithExperience) {
    ProgressionApp game;
    const Entity ada = game.body();
    game.tick();
    game.ok("assert.progress ada 1 0");
    game.ok("assert.class ada none");
    game.ok("assert.stats ada 5 5 5 5");
    EXPECT_EQ(game.app.world().get<gameplay_api::CharacterStats>(ada).max_health, 60U + 5U * 8U);
    game.ok("progression.test_xp 100");
    // 40 to level 2, 60 to level 3.
    game.ok("assert.progress ada 3 0");
    game.ok("assert.stats ada 7 7 7 7");
    EXPECT_EQ(game.app.world().get<gameplay_api::CharacterLevel>(ada).value, 3U);
}

TEST(Progression, AClassIsChosenAtTenOnceAndBringsItsAbilities) {
    ProgressionApp game;
    const Entity ada = game.body();
    game.tick();
    EXPECT_NE(game.error_of("progression.choose_class warrior"), "");
    game.ok("assert.class ada none");
    // Levels 1 to 10 need 9 * 40 + 20 * (0 + ... + 8) = 1080.
    game.ok("progression.test_xp 1080");
    game.ok("assert.progress ada 10 0");
    EXPECT_TRUE(game.app.world().get<gameplay_api::KnownAbilities>(ada).abilities.empty());
    EXPECT_NE(game.error_of("progression.choose_class wizard"), "");
    game.ok("progression.choose_class warrior");
    game.ok("assert.class ada warrior");
    game.ok("assert.knows ada cleave");
    EXPECT_NE(game.error_of("assert.knows ada rally"), "");
    // Class gains count for every level: 5 + 9 + 10.
    game.ok("assert.stats ada 24 14 14 24");
    EXPECT_NE(game.error_of("progression.choose_class warrior"), "") << "only once";
    // Level 15 brings the next; 30's is off.
    game.ok("progression.test_xp 100000");
    game.ok("assert.knows ada rally");
    EXPECT_NE(game.error_of("assert.knows ada storm"), "");
}

TEST(Progression, GearAndBuffsAddTheirStats) {
    ProgressionApp game;
    const Entity ada = game.body();
    const gameplay_api::ItemContainer equipment{
        .id = gameplay_api::container_id(gameplay_api::ContainerKind::Equipment, character().id),
        .kind = gameplay_api::ContainerKind::Equipment,
        .title = "Equipment",
        .layout = {.kind = gameplay_api::ContainerLayout::Kind::Equipment},
        .character = character().id,
        .only_in_safe_area = false,
        .drop_command = "equipment.put",
        .record_owner = "character/ada-1",
        .record_part = "equipment"};
    gameplay_api::spawn_container(game.app.world(), equipment, PlayerId{.value = 0}, std::nullopt);
    gameplay_api::spawn_item(
        game.app.world(),
        gameplay_api::PlacedItem{
            .item = {.uid = {.value = 9},
                     .base = "helmet",
                     .rarity = "rare",
                     .affixes = {{.affix = "vitality", .value = 3}, {.affix = "luck", .value = 50}},
                     .level_requirement = 1,
                     .quantity = 1,
                     .size = coresdk_math::UVec2{1, 1}},
            .place = {.container = equipment.id,
                      .x = gameplay_api::equip_slot_index(gameplay_api::EquipSlot::Head),
                      .y = 0,
                      .rotated = false}},
        PlayerId{.value = 0});
    game.app.world().add<gameplay_api::ActiveBuffs>(
        ada,
        gameplay_api::ActiveBuffs{
            .buffs = {{.ability = "rally", .stat = gameplay_api::StatKind::Strength, .amount = 4, .ticks_left = 100}}});
    game.tick();
    game.tick();
    game.ok("assert.stats ada 9 5 5 8");
}

TEST(Progression, ProgressIsSavedAndComesBack) {
    const engine_store::SharedMemoryRecordBackend shared;
    const auto store = [&shared] { return engine_store::RecordStore(shared.share()); };
    {
        ProgressionApp game(store());
        game.body();
        game.tick();
        game.ok("progression.test_xp 1100");
        game.ok("progression.choose_class warrior");
        const auto saved = store().read({.owner = "character/ada-1", .part = std::string(progress_record_part)});
        ASSERT_TRUE(saved.has_value());
        ASSERT_TRUE(saved->has_value());
        const engine_store::Json stored = saved && *saved ? (*saved)->data : engine_store::Json();
        EXPECT_EQ(stored.at("level").get<int>(), 10);
        EXPECT_EQ(stored.at("class").get<std::string>(), "warrior");
    }
    ProgressionApp again(store());
    again.body();
    again.tick();
    again.ok("assert.progress ada 10 20");
    again.ok("assert.class ada warrior");
}

ProgressionConfig with_sound(float volume) {
    ProgressionConfig config;
    config.level_up_sound = gameplay_api::SoundCue{.path = "sounds/level_up.wav", .volume = volume};
    return config;
}

TEST(Sounds, ALevelUpIsHeardOnceByItsPlayerOnly) {
    ProgressionApp game(engine_store::RecordStore::in_memory(), with_sound(0.5F));
    game.body();
    // Another player's body levels silently here.
    game.body("bob", 1);
    game.tick();
    game.tick();
    EXPECT_TRUE(game.heard().empty()) << "the first sight is silent";
    // Two levels in one tick: one sound, for the level reached.
    game.ok("progression.test_xp 100");
    EXPECT_EQ(game.heard(), (std::vector<std::pair<std::string, bool>>{{"level/ada/3", false}}));
    for (int i = 0; i < 10; ++i) {
        game.tick();
    }
    EXPECT_TRUE(game.heard().empty()) << "a level up is heard once";
    game.ok("progression.test_xp 80");
    EXPECT_EQ(game.heard(), (std::vector<std::pair<std::string, bool>>{{"level/ada/4", false}}));
}

// A level up right after ticks in which the body was not this machine's is heard: what was heard is not forgotten.
TEST(Sounds, ALevelUpAfterTheBodyWasNotSeenIsHeard) {
    ProgressionApp game(engine_store::RecordStore::in_memory(), with_sound(0.5F));
    game.body();
    game.tick();
    game.tick();
    auto& solo = game.app.world().resource<gameplay_api::SoloPlayer>();
    const gameplay_api::SoloPlayer own = solo;
    solo = gameplay_api::SoloPlayer{PlayerId{.value = 7}};
    game.tick();
    solo = own;
    game.ok("progression.test_xp 100");
    EXPECT_EQ(game.heard(), (std::vector<std::pair<std::string, bool>>{{"level/ada/3", false}}));
}

TEST(Sounds, LevelUpsAreSilentByDefault) {
    ProgressionApp game;
    game.body();
    game.tick();
    game.ok("progression.test_xp 100");
    game.ok("assert.progress ada 3 0");
    EXPECT_TRUE(game.heard().empty());
}

TEST(Config, ATooLoudLevelUpNamesItsField) {
    try {
        const ProgressionApp game(engine_store::RecordStore::in_memory(), with_sound(99.0F));
        FAIL() << "expected a FatalError";
    } catch (const engine_api::FatalError& error) {
        EXPECT_NE(std::string(error.what()).find("invalid ProgressionConfig: level_up_sound"), std::string::npos)
            << error.what();
    }
}

TEST(Config, AnEmptyCurveIsRefused) {
    ProgressionConfig config;
    config.curve.first = 0;
    EXPECT_FALSE(config.validate().has_value());
}

}  // namespace
}  // namespace retreat::modules_progression
