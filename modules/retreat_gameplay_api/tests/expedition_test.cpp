// Replaces the tests of `expedition.rs`.
#include "retreat_gameplay_api/expedition.hpp"

#include <gtest/gtest.h>

#include <string>

namespace retreat::gameplay_api {
namespace {

EntryPortalSpot portal(const std::string& name, float x) {
    return EntryPortalSpot{
        .name = name, .position = Vec3{x, 0.0F, 0.0F}, .radius = 2.0F, .dungeon = AreaId{.value = "d"}};
}

Area test_area(const std::string& id, float x) {
    return Area{.id = AreaId{.value = id},
                .name = id,
                .rules = AreaRules{.safe = false, .pvp = true, .tier = 1, .max_entry_level = {}},
                .min = Vec2{x - 10.0F, -10.0F},
                .max = Vec2{x + 10.0F, 10.0F},
                .home = false};
}

TEST(Expedition, TheNearestPortalInReachIsUsed) {
    const EntryPortalSpots spots{.spots = {portal("a", 0.0F), portal("b", 3.0F)}};
    ASSERT_NE(spots.near(Vec3{1.0F, 0.0F, 0.0F}), nullptr);
    EXPECT_EQ(spots.near(Vec3{1.0F, 0.0F, 0.0F})->name, "a");
    ASSERT_NE(spots.near(Vec3{2.0F, 0.0F, 0.0F}), nullptr);
    EXPECT_EQ(spots.near(Vec3{2.0F, 0.0F, 0.0F})->name, "b");
    EXPECT_EQ(spots.near(Vec3{9.0F, 0.0F, 0.0F}), nullptr);
}

TEST(Expedition, AnAnnouncementKnowsItsAgeWhateverItsLifetime) {
    Announcement long_one = Announcement::create("long", 5000);
    long_one.ticks_left = 4000;
    const Announcement short_one = Announcement::create("short", 100);
    EXPECT_EQ(long_one.age_ticks(), 1000U);
    EXPECT_EQ(short_one.age_ticks(), 0U) << "the newer one, though it ends sooner";
}

TEST(Expedition, EachDungeonHasItsEntrance) {
    const MapAreas areas{.areas = {test_area("a", 0.0F), test_area("b", 100.0F)}};
    const DungeonEntrances entrances{
        .entrances = {DungeonEntrance{.name = "b_gate", .feet = Vec3{95.0F, 0.0F, 0.0F}, .yaw = 0.0F, .radius = 1.5F}}};
    const DungeonEntrance* b = entrances.of_area(areas, AreaId{.value = "b"});
    ASSERT_NE(b, nullptr);
    EXPECT_EQ(b->name, "b_gate");
    EXPECT_EQ(entrances.of_area(areas, AreaId{.value = "a"}), nullptr);
    EXPECT_NE(entrances.near(Vec3{96.0F, 0.0F, 0.5F}), nullptr);
    EXPECT_EQ(entrances.near(Vec3{98.0F, 0.0F, 0.0F}), nullptr);
}

}  // namespace
}  // namespace retreat::gameplay_api
