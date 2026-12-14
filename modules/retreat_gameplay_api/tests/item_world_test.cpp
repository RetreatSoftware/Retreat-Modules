// Replaces the Rust test of crates/retreat_gameplay_api/src/item_world.rs and the `shops` world tests of
// crates/retreat_gameplay_api/tests/gameplay_api/main.rs.
#include "retreat_gameplay_api/item_world.hpp"

#include <gtest/gtest.h>

#include <memory>

#include "retreat_engine_api/app.hpp"
#include "retreat_gameplay_api/economy.hpp"
#include "retreat_gameplay_api/messages.hpp"

namespace retreat::gameplay_api {
namespace {

using engine_api::World;

TEST(ItemRecords, TheRecordFormatKeepsEverythingOfAnItem) {
    const ContainerId container{.value = "bag/ada-1"};
    const std::vector<PlacedItem> items = {
        PlacedItem{.item = GridItem{.uid = ItemUid{.value = 42},
                                    .base = "short_sword",
                                    .rarity = "rare",
                                    .affixes = {RolledAffix{.affix = "strength", .value = 7}},
                                    .level_requirement = 4,
                                    .quantity = 1,
                                    .size = UVec2{1, 3}},
                   .place = ItemPlace{.container = container, .x = 2, .y = 1, .rotated = true}}};
    const auto read = items_from_record(container_record(items), container);
    ASSERT_TRUE(read.has_value()) << read.error().message;
    EXPECT_EQ(*read, items);
    EXPECT_FALSE(items_from_record(engine_store::Json::object(), container).has_value());
}

PlayingCharacter character() {
    return PlayingCharacter{.id = CharacterId{.value = "ada-1"}, .name = "Ada", .account = AccountId{.value = "ada"}};
}

ItemContainer grid(ContainerKind kind) {
    const PlayingCharacter playing = character();
    return ItemContainer{.id = container_id(kind, playing.id),
                         .kind = kind,
                         .title = std::string(word(kind)),
                         .layout = ContainerLayout::grid(4, 4, 0),
                         .character = playing.id,
                         .only_in_safe_area = false,
                         .drop_command = std::string(word(kind)) + ".put",
                         .record_owner = character_record_owner(playing.id),
                         .record_part = std::string(word(kind))};
}

GridItem cap(std::uint64_t uid) {
    return GridItem{.uid = ItemUid{.value = uid},
                    .base = "cap",
                    .rarity = "common",
                    .affixes = {},
                    .level_requirement = 0,
                    .quantity = 1,
                    .size = UVec2{1, 1}};
}

PlacedItem cap_in(std::uint64_t uid, const ContainerId& container, std::uint32_t x, std::uint32_t y) {
    return PlacedItem{.item = cap(uid), .place = ItemPlace{.container = container, .x = x, .y = y, .rotated = false}};
}

// A world with Ada playing, her bag and a container of `kind` holding a copy `uid`.
std::unique_ptr<engine_api::App> app_with(ContainerKind kind, std::uint64_t uid) {
    auto app = std::make_unique<engine_api::App>();
    World& world = app->world();
    world.insert_resource(engine_store::RecordStore::in_memory());
    add_message<ShopTakeRequested>(*app);
    const auto body = world.spawn_named("player_0");
    world.add<PlayerId>(*body, PlayerId{.value = 0});
    world.add<PlayingCharacter>(*body, character());
    spawn_container(world, grid(ContainerKind::Bag), PlayerId{.value = 0}, std::nullopt);
    spawn_container(world, grid(kind), PlayerId{.value = 0}, std::nullopt);
    spawn_item(world, cap_in(uid, container_id(kind, character().id), 0, 0), PlayerId{.value = 0});
    return app;
}

TEST(Shops, AShopCopyDraggedIntoTheBagIsATakeRequestNotAMove) {
    const auto app = app_with(ContainerKind::Vendor, display_uid_base);
    World& world = app->world();
    const ContainerId bag = container_id(ContainerKind::Bag, character().id);
    const auto moved = move_item(world, PlayerId{.value = 0}, ItemUid{.value = display_uid_base}, bag, 2, 1, false);
    ASSERT_TRUE(moved.has_value()) << moved.error().message;
    const std::vector<ShopTakeRequested>& taken = read_messages<ShopTakeRequested>(world);
    ASSERT_EQ(taken.size(), 1U);
    EXPECT_EQ(taken[0].copy, ItemUid{.value = display_uid_base});
    EXPECT_EQ(taken[0].to, bag);
    EXPECT_EQ(taken[0].x, 2U);
    EXPECT_EQ(taken[0].y, 1U);
    const auto copy = placed_item(world, ItemUid{.value = display_uid_base});
    ASSERT_TRUE(copy.has_value());
    EXPECT_EQ(copy.value_or(PlacedItem{}).place.container.value, "vendor/ada-1") << "the copy stays";
}

TEST(Shops, DisplayCopiesAreNeverWrittenOrMoved) {
    const auto app = app_with(ContainerKind::TradeView, display_uid_base);
    World& world = app->world();
    const ContainerId bag = container_id(ContainerKind::Bag, character().id);
    const auto refused = move_item(world, PlayerId{.value = 0}, ItemUid{.value = display_uid_base}, bag, 0, 0, false);
    ASSERT_FALSE(refused.has_value());
    EXPECT_EQ(refused.error().message, "the trade_view only shows copies; nothing moved");
    ItemTransaction transaction;
    transaction.put.push_back(cap_in(5, container_id(ContainerKind::TradeView, character().id), 1, 1));
    EXPECT_FALSE(apply_item_transaction(world, PlayerId{.value = 0}, std::move(transaction)).has_value())
        << "a transaction into copies is refused";
    const auto saved = world.resource<engine_store::RecordStore>().read(
        engine_store::RecordKey{.owner = "character/ada-1", .part = "trade_view"});
    ASSERT_TRUE(saved.has_value());
    EXPECT_FALSE(saved->has_value()) << "nothing was saved";
}

TEST(Shops, ATransactionDeletesRecordsInItsBatch) {
    const auto app = app_with(ContainerKind::Chest, 3);
    World& world = app->world();
    const engine_store::RecordKey listing{.owner = "market/dev", .part = "l3"};
    engine_store::Json data = engine_store::Json::object();
    data["items"] = engine_store::Json::array();
    ASSERT_TRUE(world.resource<engine_store::RecordStore>().put(listing, 1, data).has_value());
    ItemTransaction transaction;
    transaction.put.push_back(cap_in(3, container_id(ContainerKind::Bag, character().id), 0, 0));
    transaction.records.remove.push_back(listing);
    const auto applied = apply_item_transaction(world, PlayerId{.value = 0}, std::move(transaction));
    ASSERT_TRUE(applied.has_value()) << applied.error().message;
    const auto& store = world.resource<engine_store::RecordStore>();
    const auto gone = store.read(listing);
    ASSERT_TRUE(gone.has_value());
    EXPECT_FALSE(gone->has_value());
    const auto bag = store.read(engine_store::RecordKey{.owner = "character/ada-1", .part = "bag"});
    ASSERT_TRUE(bag.has_value());
    EXPECT_TRUE(bag->has_value());
}

TEST(Shops, AnotherServiceWindowCountsButTheOwnKindDoesNot) {
    const auto app = app_with(ContainerKind::Market, display_uid_base);
    World& world = app->world();
    const CharacterId ada = character().id;
    EXPECT_FALSE(other_service_window_open(world, ada, ContainerKind::Market));
    EXPECT_TRUE(other_service_window_open(world, ada, ContainerKind::Vendor));
    EXPECT_FALSE(other_service_window_open(world, CharacterId{.value = "bob-1"}, ContainerKind::Vendor))
        << "only the character's own windows";
}

}  // namespace
}  // namespace retreat::gameplay_api
