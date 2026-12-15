// The C++ placement rules against the Rust ones: `migration/reference/grid_inventory.json` holds 300 random grids with
// their first free spots, fit checks and gold stack plans, 120 window arrangements and 656 move decisions (bag, chest,
// equipment, stacking, the two-handed rule), as the frozen Rust build produced them. The rules are the contract's;
// this proves them for every module that moves items. Native only: it reads the repository's files.
#include <gtest/gtest.h>

#include <fstream>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/economy.hpp"

namespace retreat::modules_grid_inventory {
namespace {

using namespace gameplay_api;
using Json = nlohmann::ordered_json;

Json golden() {
    std::ifstream stream(RETREAT_MODULES_ROOT "/migration/reference/grid_inventory.json", std::ios::binary);
    return Json::parse(stream, nullptr, false);
}

GridItemCatalog catalog_of(const Json& data) {
    GridItemCatalog catalog;
    for (const Json& base : data.at("bases")) {
        ItemBase made;
        made.id = base.at("id").get<std::string>();
        made.name = made.id;
        made.size = UVec2{base.at("size")[0].get<std::uint32_t>(), base.at("size")[1].get<std::uint32_t>()};
        for (const Json& slot : base.at("slots")) {
            made.slots.push_back(*equip_slot_from_index(slot.get<std::uint32_t>()));
        }
        made.two_handed = base.at("two_handed").get<bool>();
        made.max_stack = base.at("max_stack").get<std::uint32_t>();
        made.rollable = base.at("rollable").get<bool>();
        catalog.bases.push_back(std::move(made));
    }
    return catalog;
}

// [uid, base, quantity, size_x, size_y, x, y, rotated] in `container`.
PlacedItem placed_of(const Json& row, const ContainerId& container) {
    return PlacedItem{.item = GridItem{.uid = ItemUid{.value = row[0].get<std::uint64_t>()},
                                       .base = row[1].get<std::string>(),
                                       .rarity = "common",
                                       .affixes = {},
                                       .level_requirement = 1,
                                       .quantity = row[2].get<std::uint32_t>(),
                                       .size = UVec2{row[3].get<std::uint32_t>(), row[4].get<std::uint32_t>()}},
                      .place = ItemPlace{.container = container,
                                         .x = row[5].get<std::uint32_t>(),
                                         .y = row[6].get<std::uint32_t>(),
                                         .rotated = row[7].get<bool>()}};
}

std::vector<PlacedItem> items_of(const Json& rows, const ContainerId& container) {
    std::vector<PlacedItem> items;
    for (const Json& row : rows) {
        items.push_back(placed_of(row, container));
    }
    return items;
}

ItemContainer container_of(ContainerKind kind, ContainerLayout layout, bool safe_only) {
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

TEST(GridInventoryGolden, PlacementAndWindowRulesMatchRust) {
    const Json reference = golden();
    ASSERT_FALSE(reference.is_discarded()) << "migration/reference/grid_inventory.json cannot be read";
    const GridItemCatalog catalog = catalog_of(reference.at("catalog"));
    const ContainerId bag_id{.value = "bag/ada-1"};

    ASSERT_EQ(reference.at("first_free_spot").size(), 300U);
    for (const Json& expected : reference.at("first_free_spot")) {
        const auto columns = expected.at("columns").get<std::uint32_t>();
        const auto rows = expected.at("rows").get<std::uint32_t>();
        const auto items = items_of(expected.at("items"), bag_id);
        for (const Json& probe : expected.at("first_free_spot")) {
            const auto spot = first_free_spot(columns, rows, items,
                                              UVec2{probe[0].get<std::uint32_t>(), probe[1].get<std::uint32_t>()});
            if (probe[2].is_null()) {
                EXPECT_FALSE(spot.has_value()) << expected.at("case");
            } else {
                if (!spot.has_value()) {
                    FAIL() << expected.at("case");
                }
                EXPECT_EQ(Json::array({spot->at.x, spot->at.y, spot->rotated}), probe[2]) << expected.at("case");
            }
        }
        const UVec2 below = chest_place_below(items);
        EXPECT_EQ(Json::array({below.x, below.y}), expected.at("chest_place_below")) << expected.at("case");
    }

    ASSERT_EQ(reference.at("fits_in_grid").size(), 300U);
    for (const Json& expected : reference.at("fits_in_grid")) {
        const auto columns = expected.at("columns").get<std::uint32_t>();
        const auto rows = expected.at("rows").get<std::uint32_t>();
        const auto items = items_of(expected.at("items"), bag_id);
        const UVec2 at{expected.at("at")[0].get<std::uint32_t>(), expected.at("at")[1].get<std::uint32_t>()};
        const UVec2 size{expected.at("size")[0].get<std::uint32_t>(), expected.at("size")[1].get<std::uint32_t>()};
        const ItemUid ignore{.value = expected.at("ignore").get<std::uint64_t>()};
        EXPECT_EQ(fits_in_grid(columns, rows, items, ignore, at, size), expected.at("fits").get<bool>())
            << expected.dump();
        Json under = Json::array();
        for (const PlacedItem* placed : items_under(items, ignore, at, size)) {
            under.push_back(placed->item.uid.value);
        }
        EXPECT_EQ(under, expected.at("under")) << expected.dump();
    }

    ASSERT_EQ(reference.at("plan_stack_add").size(), 300U);
    for (const Json& expected : reference.at("plan_stack_add")) {
        const auto items = items_of(expected.at("items"), bag_id);
        const auto plan = plan_stack_add(
            expected.at("columns").get<std::uint32_t>(), expected.at("rows").get<std::uint32_t>(), items, "gold",
            UVec2{1, 1}, expected.at("max_stack").get<std::uint32_t>(), expected.at("quantity").get<std::uint32_t>());
        if (expected.at("plan").is_null()) {
            EXPECT_FALSE(plan.has_value()) << expected.dump();
            continue;
        }
        if (!plan.has_value()) {
            FAIL() << expected.dump();
        }
        Json grown = Json::array();
        for (const PlacedItem& stack : plan->grown) {
            grown.push_back(Json::array({stack.item.uid.value, stack.item.quantity}));
        }
        Json fresh = Json::array();
        for (const NewStack& stack : plan->new_stacks) {
            fresh.push_back(Json::array({stack.at.x, stack.at.y, stack.rotated, stack.quantity}));
        }
        EXPECT_EQ(grown, expected.at("plan").at("grown")) << expected.dump();
        EXPECT_EQ(fresh, expected.at("plan").at("new")) << expected.dump();
    }

    ASSERT_EQ(reference.at("arrange_items").size(), 120U);
    for (const Json& expected : reference.at("arrange_items")) {
        std::vector<GridItem> items;
        for (const Json& row : expected.at("items")) {
            items.push_back(GridItem{.uid = ItemUid{.value = row[0].get<std::uint64_t>()},
                                     .base = row[1].get<std::string>(),
                                     .rarity = "common",
                                     .affixes = {},
                                     .level_requirement = 1,
                                     .quantity = 1,
                                     .size = UVec2{row[2].get<std::uint32_t>(), row[3].get<std::uint32_t>()}});
        }
        const ArrangedItems arranged =
            arrange_items(items, expected.at("columns").get<std::uint32_t>(),
                          expected.at("min_rows").get<std::uint32_t>(), expected.at("max_rows").get<std::uint32_t>());
        Json placed = Json::array();
        for (const ArrangedItem& item : arranged.items) {
            placed.push_back(Json::array({item.item.uid.value, item.at.x, item.at.y, item.rotated}));
        }
        EXPECT_EQ(arranged.rows, expected.at("rows").get<std::uint32_t>()) << expected.dump();
        EXPECT_EQ(placed, expected.at("placed")) << expected.dump();
    }

    const ItemContainer bag = container_of(ContainerKind::Bag, ContainerLayout::grid(8, 5, 0), false);
    const ItemContainer chest = container_of(ContainerKind::Chest, ContainerLayout::grid(8, 8, 4), true);
    const ItemContainer equipment = container_of(ContainerKind::Equipment, ContainerLayout::equipment(), false);
    ASSERT_EQ(reference.at("plan_move").size(), 656U);
    for (const Json& expected : reference.at("plan_move")) {
        const std::string to_word = expected.at("to").get<std::string>();
        const ItemContainer& to = to_word == "bag" ? bag : (to_word == "chest" ? chest : equipment);
        const auto to_items = items_of(expected.at("to_items"), to.id);
        const Json& moving_row = expected.at("item");
        const ItemBase* base = catalog.base(moving_row[1].get<std::string>());
        ASSERT_NE(base, nullptr);
        const GridItem moving{.uid = ItemUid{.value = moving_row[0].get<std::uint64_t>()},
                              .base = base->id,
                              .rarity = "common",
                              .affixes = {},
                              .level_requirement = moving_row[3].get<std::uint32_t>(),
                              .quantity = moving_row[2].get<std::uint32_t>(),
                              .size = base->size};
        const MoveContext context{.catalog = &catalog,
                                  .level = expected.at("level").get<std::uint32_t>(),
                                  .in_safe_area = expected.at("in_safe_area").get<bool>()};
        const auto outcome = plan_move(context, moving, bag, to, to_items, expected.at("x").get<std::uint32_t>(),
                                       expected.at("y").get<std::uint32_t>(), expected.at("rotated").get<bool>());
        Json result = Json::object();
        if (!outcome) {
            result["refused"] = outcome.error().message;
        } else if (outcome->kind == MoveOutcome::Kind::Placed) {
            result["placed"] = Json::array({outcome->place.x, outcome->place.y, outcome->place.rotated});
        } else {
            result["stacked"] = Json::array({outcome->into.value, outcome->amount});
        }
        EXPECT_EQ(result, expected.at("result")) << expected.dump();
    }
}

}  // namespace
}  // namespace retreat::modules_grid_inventory
