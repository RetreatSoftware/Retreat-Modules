// The pure rules of the areas module. Replaces the Rust tests of `retreat_module_areas/tests/areas/main.rs`:
//   the_area_is_where_the_character_stands_else_the_last_one_else_home -> TheAreaIsWhereTheCharacterStands...
//   needed_areas_* (five tests)                                         -> NeededAreas*
//   without_an_own_character_only_home_art_is_wanted_...                -> WithoutAnOwnCharacter...
//   the_own_area_is_wanted_and_required_and_near_doors_load_...         -> TheOwnAreaIsWantedAndRequired...
#include <gtest/gtest.h>

#include <string>
#include <string_view>
#include <vector>

#include "harness.hpp"

namespace retreat::modules_areas {
namespace {

using gameplay_api::Vec3;
using testing::two_areas;

std::vector<std::string> names(const AreaIdSet& set) {
    return {set.begin(), set.end()};
}

AreaIdSet set_of(std::initializer_list<std::string> values) {
    return {values.begin(), values.end()};
}

using Views = std::vector<std::string_view>;

TEST(AreaRule, TheAreaIsWhereTheCharacterStandsElseTheLastOneElseHome) {
    const auto areas = two_areas();
    const gameplay_api::AreaId cave{"cave"};
    EXPECT_EQ(area_for(areas, {1.0F, 0.0F, 1.0F}, nullptr)->id.value, "city");
    EXPECT_EQ(area_for(areas, {95.0F, 3.0F, 0.0F}, nullptr)->id.value, "cave");
    EXPECT_EQ(area_for(areas, {50.0F, -20.0F, 0.0F}, &cave)->id.value, "cave")
        << "between areas a character keeps its area";
    EXPECT_EQ(area_for(areas, {50.0F, 0.0F, 0.0F}, nullptr)->id.value, "city");
    EXPECT_EQ(area_for(gameplay_api::MapAreas{}, Vec3{}, nullptr), nullptr);
}

TEST(NeededAreas, TheAuthorityNeedsHomeEveryCharacterAndEveryMovingBody) {
    const Views characters{"dungeon_e1", "city", "dungeon_e1"};
    const Views moving{"dungeon_d2"};
    EXPECT_EQ(needed_areas(ZoneRole::Authority, "city", std::nullopt, characters, moving),
              set_of({"city", "dungeon_d2", "dungeon_e1"}));
}

TEST(NeededAreas, AnEmptyWorldStillKeepsTheHomeAreaWhereEveryoneArrives) {
    EXPECT_EQ(needed_areas(ZoneRole::Authority, "city", std::nullopt, Views{}, Views{}), set_of({"city"}));
}

TEST(NeededAreas, AClientNeedsOnlyItsOwnCharactersArea) {
    const Views characters{"city", "dungeon_e1", "dungeon_d1"};
    const Views moving{"dungeon_s2"};
    EXPECT_EQ(needed_areas(ZoneRole::Client, "city", "dungeon_e1", characters, moving), set_of({"dungeon_e1"}));
}

TEST(NeededAreas, AClientWithoutACharacterNeedsTheHomeArea) {
    EXPECT_EQ(needed_areas(ZoneRole::Client, "city", std::nullopt, Views{}, Views{}), set_of({"city"}));
}

TEST(NeededAreas, AMapWithoutAHomeAndNobodyInItNeedsNothing) {
    EXPECT_TRUE(needed_areas(ZoneRole::Client, std::nullopt, std::nullopt, Views{}, Views{}).empty());
    EXPECT_TRUE(needed_areas(ZoneRole::Authority, std::nullopt, std::nullopt, Views{}, Views{}).empty());
}

ArtDoor door(float x, float z, const std::string& leads_to) {
    return {.position = {x, 0.0F, z}, .leads_to = leads_to};
}

TEST(WantedArt, WithoutAnOwnCharacterOnlyHomeArtIsWantedAndNothingIsRequired) {
    const std::vector<ArtDoor> doors{door(0.0F, 0.0F, "cave")};
    const auto art = wanted_art_areas("city", std::nullopt, doors, 12.0F);
    EXPECT_EQ(names(art.wanted), std::vector<std::string>{"city"});
    EXPECT_TRUE(art.required.empty()) << "a login screen never waits";
}

TEST(WantedArt, TheOwnAreaIsWantedAndRequiredAndNearDoorsLoadTheirDestination) {
    const std::vector<ArtDoor> doors{door(0.0F, -10.0F, "cave"), door(30.0F, 0.0F, "deep"), door(100.0F, 0.0F, "city")};
    const auto far = wanted_art_areas("city", OwnCharacter{.area = "city", .feet = Vec3{}}, doors, 5.0F);
    EXPECT_EQ(names(far.wanted), std::vector<std::string>{"city"});
    EXPECT_EQ(names(far.required), std::vector<std::string>{"city"});
    const auto near = wanted_art_areas("city", OwnCharacter{.area = "city", .feet = {0.0F, 0.0F, -6.0F}}, doors, 5.0F);
    EXPECT_EQ(names(near.wanted), (std::vector<std::string>{"cave", "city"})) << "the gate 4 m away";
    EXPECT_EQ(names(near.required), std::vector<std::string>{"city"}) << "a preload is never waited for";
    // In the cave by its way home: the city loads ahead; walking away frees it.
    const auto at_exit =
        wanted_art_areas("city", OwnCharacter{.area = "cave", .feet = {98.0F, 0.0F, 0.0F}}, doors, 5.0F);
    EXPECT_EQ(names(at_exit.wanted), (std::vector<std::string>{"cave", "city"}));
    EXPECT_EQ(names(at_exit.required), std::vector<std::string>{"cave"});
    const auto inside =
        wanted_art_areas("city", OwnCharacter{.area = "cave", .feet = {108.0F, 0.0F, 9.0F}}, doors, 5.0F);
    EXPECT_EQ(names(inside.wanted), std::vector<std::string>{"cave"});
}

}  // namespace
}  // namespace retreat::modules_areas
