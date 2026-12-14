// Replaces the Rust tests of crates/retreat_gameplay_api/src/container.rs.
#include "retreat_gameplay_api/container.hpp"

#include <gtest/gtest.h>

namespace retreat::gameplay_api {
namespace {

ItemBase base(const std::string& id, UVec2 size, std::vector<EquipSlot> slots, bool two_handed,
              std::uint32_t max_stack) {
    ItemBase item;
    item.id = id;
    item.name = id;
    item.size = size;
    item.slots = std::move(slots);
    item.two_handed = two_handed;
    item.max_stack = max_stack;
    item.rollable = true;
    item.color = {0.5F, 0.5F, 0.5F};
    return item;
}

GridItemCatalog catalog() {
    GridItemCatalog data;
    data.bases = {base("sword", UVec2{1, 3}, {EquipSlot::MainHand}, false, 1),
                  base("greatsword", UVec2{2, 4}, {EquipSlot::MainHand}, true, 1),
                  base("shield", UVec2{2, 2}, {EquipSlot::OffHand}, false, 1),
                  base("gold", UVec2{1, 1}, {}, false, 100)};
    data.rarities = {
        ItemRarity{.id = "common", .name = "Common", .weight = 1, .affixes = {0, 0}, .color = {1.0F, 1.0F, 1.0F}}};
    return data;
}

GridItem item(std::uint64_t uid, const std::string& of, std::uint32_t quantity, std::uint32_t level) {
    const UVec2 size = catalog().base(of)->size;
    return GridItem{.uid = ItemUid{.value = uid},
                    .base = of,
                    .rarity = "common",
                    .affixes = {},
                    .level_requirement = level,
                    .quantity = quantity,
                    .size = size};
}

ItemContainer container(ContainerKind kind, ContainerLayout layout, bool safe_only) {
    const CharacterId character{.value = "ada-1"};
    return ItemContainer{.id = container_id(kind, character),
                         .kind = kind,
                         .title = std::string(word(kind)),
                         .layout = layout,
                         .character = character,
                         .only_in_safe_area = safe_only,
                         .drop_command = std::string(word(kind)) + ".put",
                         .record_owner = "character/ada-1",
                         .record_part = std::string(word(kind))};
}

ItemContainer bag() {
    return container(ContainerKind::Bag, ContainerLayout::grid(4, 4, 0), false);
}

PlacedItem placed(GridItem of, const ItemContainer& in, std::uint32_t x, std::uint32_t y, bool rotated) {
    return PlacedItem{.item = std::move(of),
                      .place = ItemPlace{.container = in.id, .x = x, .y = y, .rotated = rotated}};
}

std::string refusal_of(const std::expected<MoveOutcome, GameplayError>& outcome) {
    return outcome ? std::string("(allowed)") : outcome.error().message;
}

TEST(Containers, FreeSpotsGoRowByRowAndTurnAnItemThatFitsOnlyTurned) {
    const ItemContainer in = bag();
    const std::vector<PlacedItem> items = {placed(item(1, "shield", 1, 1), in, 0, 0, false)};
    EXPECT_EQ(first_free_spot(4, 4, items, UVec2{2, 2}), (GridSpot{.at = UVec2{2, 0}, .rotated = false}));
    // A 4x1 item in a 3-wide, 4-high grid fits only standing.
    EXPECT_EQ(first_free_spot(3, 4, {}, UVec2{4, 1}), (GridSpot{.at = UVec2{0, 0}, .rotated = true}));
    std::vector<PlacedItem> full;
    full.reserve(4);
    for (std::uint32_t i = 0; i < 4; ++i) {
        full.push_back(placed(item(10 + i, "sword", 1, 1), in, i, 0, false));
    }
    EXPECT_EQ(first_free_spot(4, 3, full, UVec2{1, 1}), std::nullopt);
}

TEST(Containers, AGridMoveNeedsFreeCellsAndStacksOntoTheSameBase) {
    const GridItemCatalog data = catalog();
    const ItemContainer in = bag();
    const std::vector<PlacedItem> items = {placed(item(1, "shield", 1, 1), in, 0, 0, false),
                                           placed(item(2, "gold", 90, 1), in, 3, 3, false)};
    const GridItem sword = item(3, "sword", 1, 1);
    const MoveContext context{.catalog = &data, .level = 1, .in_safe_area = false};
    EXPECT_FALSE(plan_move(context, sword, in, in, items, 1, 0, false).has_value());
    const auto turned = plan_move(context, sword, in, in, items, 0, 2, true);
    ASSERT_TRUE(turned.has_value());
    EXPECT_EQ(*turned, MoveOutcome::placed(ItemPlace{.container = in.id, .x = 0, .y = 2, .rotated = true}));
    const GridItem gold = item(4, "gold", 25, 1);
    const auto stacked = plan_move(context, gold, in, in, items, 3, 3, false);
    ASSERT_TRUE(stacked.has_value());
    EXPECT_EQ(*stacked, MoveOutcome::stacked(ItemUid{.value = 2}, 10));
}

TEST(Containers, EquippingChecksSlotLevelAndHands) {
    const GridItemCatalog data = catalog();
    const ItemContainer equipment = container(ContainerKind::Equipment, ContainerLayout::equipment(), false);
    const std::uint32_t main = equip_slot_index(EquipSlot::MainHand);
    const std::uint32_t off = equip_slot_index(EquipSlot::OffHand);
    const MoveContext context{.catalog = &data, .level = 3, .in_safe_area = false};
    const ItemContainer from = bag();
    const std::string low = refusal_of(plan_move(context, item(1, "sword", 1, 5), from, equipment, {}, main, 0, false));
    EXPECT_NE(low.find("needs level 5 (you are level 3)"), std::string::npos) << low;
    const GridItem shield = item(2, "shield", 1, 1);
    EXPECT_NE(refusal_of(plan_move(context, shield, from, equipment, {}, main, 0, false)).find("cannot be worn"),
              std::string::npos);
    const std::vector<PlacedItem> with_shield = {placed(shield, equipment, off, 0, false)};
    const GridItem great = item(3, "greatsword", 1, 1);
    EXPECT_NE(refusal_of(plan_move(context, great, from, equipment, with_shield, main, 0, false)).find("both hands"),
              std::string::npos);
    const std::vector<PlacedItem> with_great = {placed(great, equipment, main, 0, false)};
    EXPECT_NE(refusal_of(plan_move(context, shield, from, equipment, with_great, off, 0, false)).find("two-handed"),
              std::string::npos);
    EXPECT_NE(refusal_of(plan_move(context, item(4, "sword", 1, 1), from, equipment, with_great, main, 0, false))
                  .find("take it off first"),
              std::string::npos);
}

TEST(Containers, ACityOnlyContainerRefusesOutsideASafeArea) {
    const GridItemCatalog data = catalog();
    const ItemContainer chest = container(ContainerKind::Chest, ContainerLayout::grid(8, 8, 4), true);
    const GridItem sword = item(1, "sword", 1, 1);
    const MoveContext outside{.catalog = &data, .level = 1, .in_safe_area = false};
    const MoveContext inside{.catalog = &data, .level = 1, .in_safe_area = true};
    EXPECT_NE(refusal_of(plan_move(outside, sword, bag(), chest, {}, 0, 0, false)).find("only be used in the city"),
              std::string::npos);
    EXPECT_TRUE(plan_move(inside, sword, bag(), chest, {}, 0, 0, false).has_value());
}

TEST(Containers, GoldFillsExistingStacksFirstThenNewOnesOrRefusesWhenItCannotFit) {
    const ItemContainer in = bag();
    const std::vector<PlacedItem> items = {placed(item(1, "gold", 70, 1), in, 0, 0, false),
                                           placed(item(2, "shield", 1, 1), in, 1, 0, false)};
    const auto plan = plan_stack_add(4, 4, items, "gold", UVec2{1, 1}, 100, 250);
    ASSERT_TRUE(plan.has_value());
    const auto plan_value = plan.value_or(StackPlan{});
    ASSERT_EQ(plan_value.grown.size(), 1U);
    EXPECT_EQ(plan_value.grown[0].item.quantity, 100U);
    const std::vector<NewStack> expected = {NewStack{.at = UVec2{3, 0}, .rotated = false, .quantity = 100},
                                            NewStack{.at = UVec2{0, 1}, .rotated = false, .quantity = 100},
                                            NewStack{.at = UVec2{3, 1}, .rotated = false, .quantity = 20}};
    EXPECT_EQ(plan_value.new_stacks, expected);
    EXPECT_FALSE(plan_stack_add(1, 1, {}, "gold", UVec2{1, 1}, 100, 101).has_value());
}

TEST(Containers, IdsAndNamesAreDerivedFromKindAndCharacter) {
    const ContainerId id = container_id(ContainerKind::Chest, CharacterId{.value = "bob-2"});
    EXPECT_EQ(id.value, "chest/bob-2");
    EXPECT_EQ(container_entity_name(id), "container_chest_bob-2");
}

// Replaces `the_trade_offer_is_carried_and_shops_are_not_saved` of tests/gameplay_api/main.rs.
TEST(Containers, TheTradeOfferIsCarriedAndShopsAreNotSaved) {
    EXPECT_TRUE(is_carried(ContainerKind::TradeOffer));
    EXPECT_TRUE(is_saved(ContainerKind::TradeOffer));
    for (const ContainerKind kind : {ContainerKind::Vendor, ContainerKind::Market, ContainerKind::TradeView}) {
        EXPECT_FALSE(is_saved(kind));
        EXPECT_FALSE(is_carried(kind));
    }
    EXPECT_TRUE(is_shop(ContainerKind::Vendor));
    EXPECT_TRUE(is_shop(ContainerKind::Market));
    EXPECT_FALSE(is_shop(ContainerKind::TradeView));
}

}  // namespace
}  // namespace retreat::gameplay_api
