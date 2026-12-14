// Replaces the Rust test of crates/retreat_gameplay_api/src/shown_equipment.rs.
#include "retreat_gameplay_api/shown_equipment.hpp"

#include <gtest/gtest.h>

namespace retreat::gameplay_api {
namespace {

TEST(ShownEquipment, TheBaseOfASlotIsFoundAndAnEmptySlotHasNone) {
    const ShownEquipment shown{.worn = {WornItem{.slot = EquipSlot::Chest, .base = "chain_shirt"},
                                        WornItem{.slot = EquipSlot::MainHand, .base = "short_sword"}}};
    EXPECT_EQ(shown.base_in(EquipSlot::MainHand), "short_sword");
    EXPECT_EQ(shown.base_in(EquipSlot::Head), std::nullopt);
}

}  // namespace
}  // namespace retreat::gameplay_api
