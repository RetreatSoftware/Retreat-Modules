// Replaces the drawing unit tests of `special.rs`: cracks_grow_from_the_middle_to_the_rim_by_the_hit,
// boulders_fall_from_out_of_view_land_at_the_hit_lie_a_moment_then_go,
// the_impact_dust_grows_and_fades_and_the_debris_flies_out_and_lands,
// the_telegraph_has_its_parts_on_every_spot_and_rocks_only_while_they_fall,
// a_box_shows_its_area_until_the_hit_then_a_short_flash_then_nothing,
// a_shockwave_shows_its_reach_until_the_hit_then_only_its_travelling_ring,
// staggered_crystals_rise_on_each_spot_at_its_own_hit,
// a_spots_crystals_are_a_cluster_of_shards_at_different_heights_and_tilts.
// (Its simulation tests, the cooldown, marked players, extra spots and escape distance, are in the simulation tests.)
#include "retreat_module_monsters/marks.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <string>
#include <vector>

#include "retreat_coresdk_math/quat.hpp"
#include "retreat_coresdk_math/trig.hpp"
#include "retreat_module_monsters/special_effects.hpp"
#include "retreat_module_monsters/special_rules.hpp"

namespace retreat::modules_monsters {
namespace {

namespace math = coresdk_math;
using Kind = PartVisual::Kind;

constexpr std::size_t crack_segments = 3;
constexpr std::size_t debris_per_spot = 6;
constexpr Vec3 up{0.0F, 1.0F, 0.0F};

// The value, or a blank one (which then fails the expectation on it): checked access tidy accepts after an ASSERT.
template <class T>
T or_blank(const std::optional<T>& value) {
    return value.value_or(T{});
}

MonsterMarkTelegraph telegraph() {
    MonsterMarkTelegraph made;
    made.color = {0.5F, 0.4F, 0.3F};
    made.opacity = 0.3F;
    made.rim = 0.12F;
    made.cracks = 6;
    made.crack_color = {1.0F, 0.4F, 0.1F};
    made.crack_glow = 1.5F;
    made.crack_width = 0.06F;
    return made;
}

float flat_length(Vec3 value) {
    return std::sqrt((value.x * value.x) + (value.z * value.z));
}

TEST(MonsterMarks, CracksGrowFromTheMiddleToTheRimByTheHit) {
    const std::vector<CrackPiece> at_start = mark_cracks(telegraph(), 2.0F, 0.0F);
    const std::vector<CrackPiece> at_hit = mark_cracks(telegraph(), 2.0F, 1.0F);
    ASSERT_EQ(at_hit.size(), 6 * crack_segments);
    const auto reach = [](const std::vector<CrackPiece>& pieces) {
        float farthest = 0.0F;
        for (const CrackPiece& piece : pieces) {
            const Vec3 half = Vec3{math::sine(piece.yaw), 0.0F, math::cosine(piece.yaw)} * (piece.length / 2.0F);
            farthest = std::max(farthest, math::length(piece.middle + half));
        }
        return farthest;
    };
    // Bent cracks end a little inside their length; none ever passes the rim.
    EXPECT_LE(reach(at_hit), 2.0F - 0.12F + 1e-4F) << reach(at_hit);
    EXPECT_GT(reach(at_hit), 1.6F) << reach(at_hit);
    EXPECT_LT(reach(at_start), 0.35F * 2.0F) << reach(at_start);
    // Evenly spread: the first pieces point round the circle.
    const float tau = 2.0F * std::numbers::pi_v<float>;
    EXPECT_LT(std::fabs(at_hit[crack_segments].yaw - at_hit[0].yaw - tau / 6.0F), 1e-5F);
}

MonsterRockfall rockfall() {
    return {.from_seconds = 1.65F,
            .height = 6.0F,
            .rocks = 2,
            .size = 0.9F,
            .color = {0.4F, 0.4F, 0.4F},
            .rest_seconds = 0.4F,
            .dust_seconds = 0.5F,
            .dust_color = {0.5F, 0.45F, 0.4F},
            .dust_opacity = 0.6F};
}

std::vector<RockPiece> mains(const std::vector<RockPiece>& pieces) {
    std::vector<RockPiece> found;
    std::ranges::copy_if(pieces, std::back_inserter(found), [](const RockPiece& piece) { return piece.main; });
    return found;
}

// The lowest point of a turned box, relative to the spot's ground.
float bottom(const RockPiece& piece) {
    const Vec3 half = piece.size * 0.5F;
    const float extent = (std::fabs(math::rotate(piece.rotation, Vec3{1.0F, 0.0F, 0.0F}).y) * half.x) +
                         (std::fabs(math::rotate(piece.rotation, Vec3{0.0F, 1.0F, 0.0F}).y) * half.y) +
                         (std::fabs(math::rotate(piece.rotation, Vec3{0.0F, 0.0F, 1.0F}).y) * half.z);
    return piece.offset.y - extent;
}

TEST(MonsterMarks, BouldersFallFromOutOfViewLandAtTheHitLieAMomentThenGo) {
    const MonsterRockfall falling = rockfall();
    EXPECT_TRUE(falling_rocks(falling, 1.1F, 1.6F, 2.0F).empty()) << "not yet";
    const auto high = mains(falling_rocks(falling, 1.1F, 1.65F, 2.0F));
    const auto mid = mains(falling_rocks(falling, 1.1F, 1.825F, 2.0F));
    const auto low = mains(falling_rocks(falling, 1.1F, 1.999F, 2.0F));
    const auto landed = mains(falling_rocks(falling, 1.1F, 2.0F, 2.0F));
    const auto resting = mains(falling_rocks(falling, 1.1F, 2.39F, 2.0F));
    ASSERT_EQ(high.size(), 2U) << "two boulders a spot";
    ASSERT_EQ(low.size(), 2U);
    ASSERT_EQ(landed.size(), 2U);
    ASSERT_EQ(resting.size(), 2U);
    EXPECT_TRUE(falling_rocks(falling, 1.1F, 2.4F, 2.0F).empty()) << "gone after the rest";
    for (std::size_t index = 0; index < 2; ++index) {
        EXPECT_GE(bottom(high[index]), 6.0F - 1e-3F) << "out of view first";
        EXPECT_LT(bottom(low[index]), 0.05F) << "near the ground just before the hit";
        EXPECT_LT(std::fabs(bottom(landed[index])), 1e-3F) << "on the ground at the hit";
        EXPECT_EQ(landed[index].offset, resting[index].offset) << "lying still";
        EXPECT_EQ(landed[index].rotation, resting[index].rotation) << "lying still";
        EXPECT_EQ(landed[index].size, resting[index].size) << "lying still";
        // Boulder-sized: most of a metre, half the circle's width or so.
        const float across = std::max(landed[index].size.x, landed[index].size.z);
        EXPECT_GE(across, 0.6F);
        EXPECT_LE(across, 1.2F);
        const float out = flat_length(landed[index].offset);
        EXPECT_LE(out + across / 2.0F, 1.1F + 0.15F) << "on the spot";
    }
    // The fall quickens: it drops more in its second half.
    EXPECT_LT(high[0].offset.y - mid[0].offset.y, mid[0].offset.y - low[0].offset.y);
    // Each boulder is two fused blocks, never below the ground once landed.
    const auto all = falling_rocks(falling, 1.1F, 2.0F, 2.0F);
    EXPECT_EQ(all.size(), 4U);
    for (const RockPiece& piece : all) {
        EXPECT_GT(bottom(piece), -1e-3F);
    }
}

TEST(MonsterMarks, TheImpactDustGrowsAndFadesAndTheDebrisFliesOutAndLands) {
    const MonsterRockfall falling = rockfall();
    EXPECT_FALSE(impact_dust(falling, 1.1F, 1.99F, 2.0F).has_value());
    EXPECT_TRUE(impact_debris(falling, 1.1F, 1.99F, 2.0F).empty());
    const auto start = impact_dust(falling, 1.1F, 2.0F, 2.0F);
    const auto later = impact_dust(falling, 1.1F, 2.4F, 2.0F);
    ASSERT_TRUE(start.has_value()) << "at the hit";
    ASSERT_TRUE(later.has_value()) << "still";
    EXPECT_LT(std::fabs(or_blank(start).opacity - 0.6F), 1e-5F);
    EXPECT_GT(or_blank(later).radius, or_blank(start).radius);
    EXPECT_LT(or_blank(later).opacity, or_blank(start).opacity);
    EXPECT_GT(or_blank(later).radius, 1.1F) << "beyond the circle";
    EXPECT_FALSE(impact_dust(falling, 1.1F, 2.5F, 2.0F).has_value()) << "over";
    const auto rising = impact_debris(falling, 1.1F, 2.25F, 2.0F);
    EXPECT_EQ(rising.size(), debris_per_spot);
    for (const RockPiece& piece : rising) {
        EXPECT_FALSE(piece.main);
        EXPECT_GT(piece.offset.y, 0.5F);
    }
    EXPECT_TRUE(impact_debris(falling, 1.1F, 2.5F, 2.0F).empty());
}

MonsterSpecialSpots cave_in_spots() {
    return {.max_marked = 3, .extra_per_mark = 2, .spacing = 2.2F};
}

std::size_t count(const std::vector<MarkPart>& parts, Kind kind) {
    return static_cast<std::size_t>(
        std::ranges::count_if(parts, [&](const MarkPart& part) { return part.visual.kind == kind; }));
}

TEST(MonsterMarks, TheTelegraphHasItsPartsOnEverySpotAndRocksOnlyWhileTheyFall) {
    MonsterSpecial special;
    special.damage = 10;
    special.min_range = 3.0F;
    special.max_range = 10.0F;
    special.hit_seconds = 2.0F;
    special.recover_seconds = 1.3F;
    special.cooldown_seconds = {8.0F, 14.0F};
    special.radius = 1.1F;
    special.telegraph = telegraph();
    special.telegraph.rockfall = rockfall();
    special.spots = cave_in_spots();
    const std::vector<Vec3> spots{Vec3{}, Vec3{3.0F, 0.0F, 0.0F}};
    const auto early = mark_parts(special, Vec3{}, spots, 0.5F);
    EXPECT_EQ(count(early, Kind::Circle), 2U);
    EXPECT_EQ(count(early, Kind::Rim), 2U);
    EXPECT_EQ(count(early, Kind::Crack), 2U * 6U * 3U);
    EXPECT_EQ(count(early, Kind::Rock), 0U);
    const auto falling = mark_parts(special, Vec3{}, spots, 1.8F);
    EXPECT_EQ(count(falling, Kind::Rock), 4U);
    EXPECT_EQ(count(falling, Kind::Chip), 4U);
    EXPECT_EQ(count(falling, Kind::Dust), 0U);
    // At the impact: no circle any more, the boulders down, dust and debris on every spot.
    const auto impact = mark_parts(special, Vec3{}, spots, 2.1F);
    EXPECT_EQ(count(impact, Kind::Circle), 0U);
    EXPECT_EQ(count(impact, Kind::Crack), 0U);
    EXPECT_EQ(count(impact, Kind::Rock), 4U);
    EXPECT_EQ(count(impact, Kind::Dust), 2U);
    EXPECT_EQ(count(impact, Kind::Chip), 4U + (2U * debris_per_spot));
    EXPECT_TRUE(mark_parts(special, Vec3{}, spots, 2.5F).empty()) << "cleared quickly";
}

MonsterSpecial shaped(MonsterSpecialArea area, std::optional<MonsterCrystals> crystals) {
    MonsterSpecial special;
    special.damage = 10;
    special.min_range = 2.0F;
    special.max_range = 7.0F;
    special.hit_seconds = 2.0F;
    special.recover_seconds = 1.5F;
    special.cooldown_seconds = {12.0F, 18.0F};
    special.radius = 7.0F;
    special.telegraph = telegraph();
    special.telegraph.crystals = crystals;
    special.aim = MonsterSpecialAim::itself();
    special.area = area;
    return special;
}

TEST(MonsterMarks, ABoxShowsItsAreaUntilTheHitThenAShortFlashThenNothing) {
    MonsterSpecial special = shaped(MonsterSpecialArea::box(3.0F, 3.0F), std::nullopt);
    special.aim = MonsterSpecialAim::ahead(2.0F);
    const std::vector<Vec3> spots{Vec3{2.0F, 0.0F, 0.0F}};
    const auto before = mark_parts(special, Vec3{}, spots, 1.0F);
    EXPECT_EQ(count(before, Kind::Area), 1U);
    EXPECT_GT(count(before, Kind::Strip), 0U);
    EXPECT_FALSE(mark_parts(special, Vec3{}, spots, 2.1F).empty()) << "the flash";
    EXPECT_TRUE(mark_parts(special, Vec3{}, spots, 2.01F + box_flash_seconds).empty());
}

TEST(MonsterMarks, AShockwaveShowsItsReachUntilTheHitThenOnlyItsTravellingRing) {
    const MonsterSpecial special =
        shaped(MonsterSpecialArea::shockwave(MonsterShockwave{
                   .speed = 7.0F, .width = 0.6F, .clear_height = 0.35F, .color = {0.4F, 0.9F, 1.0F}, .opacity = 0.7F}),
               std::nullopt);
    const std::vector<Vec3> spots{Vec3{}};
    EXPECT_GT(count(mark_parts(special, Vec3{}, spots, 1.0F), Kind::Circle), 0U);
    const auto ring = mark_parts(special, Vec3{}, spots, 2.5F);
    ASSERT_EQ(ring.size(), 1U);
    EXPECT_EQ(ring[0].visual.kind, Kind::Ring);
    EXPECT_LT(std::fabs(ring[0].visual.disc.radius - 3.5F), 1e-4F);
    EXPECT_TRUE(mark_parts(special, Vec3{}, spots, 3.1F).empty());
}

TEST(MonsterMarks, StaggeredCrystalsRiseOnEachSpotAtItsOwnHit) {
    MonsterSpecial special = shaped(MonsterSpecialArea::circles(), MonsterCrystals{.count = 3,
                                                                                   .height = 1.5F,
                                                                                   .width = 0.4F,
                                                                                   .rise_seconds = 0.2F,
                                                                                   .rest_seconds = 0.6F,
                                                                                   .color = {0.4F, 0.9F, 1.0F},
                                                                                   .glow = 2.0F});
    special.radius = 0.9F;
    special.stagger_seconds = 0.25F;
    special.aim = MonsterSpecialAim::feet();
    const std::vector<Vec3> spots{Vec3{}, Vec3{2.0F, 0.0F, 0.0F}};
    const auto crystals = [&](float seconds) {
        return count(mark_parts(special, Vec3{}, spots, seconds), Kind::Crystal);
    };
    EXPECT_EQ(crystals(1.9F), 0U);
    EXPECT_EQ(crystals(2.1F), 3U) << "the first spot's crystals, the second still marked";
    EXPECT_EQ(crystals(2.3F), 6U);
    EXPECT_EQ(crystals(2.9F), 3U) << "the first spot's are gone";
    EXPECT_LT(std::fabs(special_drawn_until(special, 2) - 3.05F), 1e-5F);
}

TEST(MonsterMarks, ASpotsCrystalsAreAClusterOfShardsAtDifferentHeightsAndTilts) {
    const MonsterCrystals crystals{.count = 6,
                                   .height = 1.4F,
                                   .width = 0.3F,
                                   .rise_seconds = 0.2F,
                                   .rest_seconds = 0.9F,
                                   .color = {0.2F, 0.7F, 1.0F},
                                   .glow = 1.0F};
    const std::vector<RockPiece> pieces = rising_crystals(crystals, 1.4F, 0.5F);
    ASSERT_EQ(pieces.size(), 6U);
    const auto tip = [](const RockPiece& piece) {
        return piece.offset + math::rotate(piece.rotation, up * (piece.size.y / 2.0F));
    };
    const auto base = [](const RockPiece& piece) {
        return piece.offset - math::rotate(piece.rotation, up * (piece.size.y / 2.0F));
    };
    float tallest = std::numeric_limits<float>::lowest();
    for (const RockPiece& piece : pieces) {
        tallest = std::max(tallest, tip(piece).y);
    }
    EXPECT_LE(tallest, crystals.height + 1e-4F) << "no tip above " << crystals.height;
    EXPECT_LT(std::fabs(tip(pieces[0]).y - tallest), 1e-4F) << "the middle shard is the tallest";
    std::vector<int> heights;
    std::vector<int> leans;
    for (const RockPiece& piece : pieces) {
        heights.push_back(static_cast<int>(piece.size.y * 100.0F));
        const Vec3 axis = math::rotate(piece.rotation, up);
        const float cosine = std::clamp(math::dot(axis, up) / math::length(axis), -1.0F, 1.0F);
        leans.push_back(static_cast<int>(std::acos(cosine) * 100.0F));
    }
    std::ranges::sort(heights);
    const auto repeated_heights = std::ranges::unique(heights);
    heights.erase(repeated_heights.begin(), repeated_heights.end());
    EXPECT_GE(heights.size(), 3U) << "several heights";
    std::ranges::sort(leans);
    const auto repeated_leans = std::ranges::unique(leans);
    leans.erase(repeated_leans.begin(), repeated_leans.end());
    EXPECT_GE(leans.size(), 3U) << "several tilts";
    for (std::size_t index = 1; index < pieces.size(); ++index) {
        const float out = flat_length(base(pieces[index]));
        EXPECT_LE(out, 1.4F * 0.3F) << "a tight cluster: " << out;
        EXPECT_GT(flat_length(tip(pieces[index])), out) << "each ring shard leans outward";
        EXPECT_LT(std::fabs(base(pieces[index]).y), 1e-4F) << "standing on the ground once grown";
    }
}

}  // namespace
}  // namespace retreat::modules_monsters
