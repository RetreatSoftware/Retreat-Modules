// Replaces the Rust tests of crates/retreat_module_equipment/tests/equipment/main.rs: the slot and level rules,
// two-handed weapons, the test level, saving, and what the character visibly wears.
#include <gtest/gtest.h>

#include <string>

#include "harness.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/shown_actions.hpp"
#include "retreat_gameplay_api/shown_equipment.hpp"

namespace retreat::modules_equipment::testing {
namespace {

bool has(const std::string& text, const char* part) {
    return text.find(part) != std::string::npos;
}

TEST(Equipment, ItemsGoOnlyInTheirSlotAndOnlyAtTheirLevel) {
    Game game;
    const auto [body, uids] = game.start({"helmet", "sword"});
    const ItemUid helmet = uids[0];
    const ItemUid sword = uids[1];
    EXPECT_TRUE(has(game.refusal("equipment.put " + std::to_string(sword.value) + " " +
                                 std::to_string(slot(EquipSlot::Head)) + " 0 0"),
                    "cannot be worn in the head slot"));
    const std::string text = game.refusal("equipment.put " + std::to_string(helmet.value) + " " +
                                          std::to_string(slot(EquipSlot::Head)) + " 0 0");
    EXPECT_TRUE(has(text, "needs level 3 (you are level 1)")) << text;
    EXPECT_TRUE(has(game.app.world().get<gameplay_api::ItemNotice>(body).text, "needs level 3"));
    game.ok("equipment.test_level_up");
    game.ok("equipment.test_level_up");
    EXPECT_EQ(game.app.world().get<gameplay_api::CharacterLevel>(body).value, 3U);
    game.put(helmet, EquipSlot::Head);
    game.ok("assert.equipped head helmet");
    game.ok("assert.equipped main_hand nothing");
    // Taking it off is a move back into the bag.
    const auto moved = gameplay_api::move_item(game.app.world(), PlayerId{.value = 0}, helmet, bag_id(), 4, 4, false);
    EXPECT_TRUE(moved.has_value()) << (moved ? "" : moved.error().message);
    game.ok("assert.equipped head nothing");
}

TEST(Equipment, ATwoHandedWeaponTakesBothHands) {
    Game game;
    const auto [body, uids] = game.start({"greatsword", "shield", "sword"});
    game.put(uids[1], EquipSlot::OffHand);
    EXPECT_TRUE(has(game.refusal("equipment.put " + std::to_string(uids[0].value) + " " +
                                 std::to_string(slot(EquipSlot::MainHand)) + " 0 0"),
                    "needs both hands"));
    game.put(uids[2], EquipSlot::MainHand);
    EXPECT_TRUE(has(game.refusal("equipment.put " + std::to_string(uids[0].value) + " " +
                                 std::to_string(slot(EquipSlot::MainHand)) + " 0 0"),
                    "take it off first"));
}

TEST(Equipment, WornItemsAreSavedAndComeBack) {
    Game game;
    const auto [body, uids] = game.start({"sword"});
    game.put(uids[0], EquipSlot::MainHand);
    game.app.world().despawn(body);
    game.app.run_fixed_tick();
    for (const engine_api::Entity entity : game.app.world().holders_of<engine_api::RemoveNetEntity>()) {
        game.app.world().despawn(entity);
    }
    EXPECT_FALSE(gameplay_api::container_entity(game.app.world(),
                                                gameplay_api::container_id(ContainerKind::Equipment, character().id))
                     .has_value());
    game.spawn_body("character_ada-1_2");
    game.app.run_fixed_tick();
    game.ok("assert.equipped main_hand sword");
}

// 2026-12-08: what a character wears is public (the base per slot), so every machine draws it; taking an item off
// takes it out of the list.
TEST(Equipment, TheWornBasesAreShownAndFollowTheEquipment) {
    Game game;
    const auto [body, uids] = game.start({"shield", "sword"});
    game.put(uids[1], EquipSlot::MainHand);
    game.put(uids[0], EquipSlot::OffHand);
    game.app.run_fixed_tick();
    const auto worn = game.app.world().get<gameplay_api::ShownEquipment>(body);
    ASSERT_EQ(worn.worn.size(), 2U);
    EXPECT_EQ(worn.worn[0], (gameplay_api::WornItem{.slot = EquipSlot::MainHand, .base = "sword"}));
    EXPECT_EQ(worn.worn[1], (gameplay_api::WornItem{.slot = EquipSlot::OffHand, .base = "shield"}));
    const auto& shown = game.app.world().get<gameplay_api::ShownActions>(body);
    EXPECT_EQ(shown.main_hand, gameplay_api::WeaponStyle::OneHanded);
    EXPECT_TRUE(shown.shield);
    const auto moved = gameplay_api::move_item(game.app.world(), PlayerId{.value = 0}, uids[1], bag_id(), 0, 0, false);
    EXPECT_TRUE(moved.has_value()) << (moved ? "" : moved.error().message);
    game.app.run_fixed_tick();
    const auto after = game.app.world().get<gameplay_api::ShownEquipment>(body);
    EXPECT_FALSE(after.base_in(EquipSlot::MainHand).has_value());
    EXPECT_EQ(after.base_in(EquipSlot::OffHand), "shield");
    EXPECT_FALSE(game.app.world().get<gameplay_api::ShownActions>(body).main_hand.has_value());
}

// New in C++ (no Rust test): the client only sends its request, the panel, the assertion's errors.
TEST(Equipment, AClientOnlySendsItsRequestAndTheTestPanelFollowsTheSwitch) {
    Game game;
    const auto [body, uids] = game.start({"sword"});
    game.app.world().resource<engine_api::NetInputQueue>().accepting = true;
    const std::string line =
        "equipment.put " + std::to_string(uids[0].value) + " " + std::to_string(slot(EquipSlot::MainHand)) + " 0 0";
    game.ok(line);
    EXPECT_EQ(game.app.world().resource<engine_api::NetInputQueue>().lines, std::vector<std::string>{line});
    game.ok("assert.equipped main_hand nothing");
    EXPECT_TRUE(
        has(game.error_of("assert.equipped main_hand sword"), "the main_hand slot holds nothing, expected sword"));
    EXPECT_TRUE(has(game.error_of("assert.equipped tail sword"), "unknown slot `tail`"));
    game.app.run_schedule(engine_api::Schedule::Update);
    EXPECT_FALSE(game.app.world().resource<engine_api::UiPanels>().is_visible(test_panel_id)) << "tests are off";
}

TEST(Equipment, ClientsMaySendTestLevelsOnlyWhenTestsAreOn) {
    const auto allowed = [](bool test_commands) {
        engine_api::App app;
        app.world().insert_resource(engine_store::RecordStore::in_memory());
        app.insert_resource(EquipmentConfig{.test_commands = test_commands});
        install_equipment(app);
        return app.world().resource<engine_api::NetAllowedCommands>().ids.contains("equipment.test_level_up");
    };
    EXPECT_FALSE(allowed(false));
    EXPECT_TRUE(allowed(true));
}

}  // namespace
}  // namespace retreat::modules_equipment::testing
