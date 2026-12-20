// The C++ rules against the Rust ones: `migration/reference/monsters.json` holds 1500 decisions of the behaviour rule,
// 400 special picks, 450 cooldown draws, 150 spot layouts, 250 hit shapes and 200 shockwave questions as the frozen
// Rust build produced them (generator: migration/reference/dump_source/select.rs.txt, function `monsters`). Floats that
// are computed carry their IEEE bits; those are compared within a few units in the last place (the C++ trig is
// CoreSDK's, the Rust one libm's), everything else exactly. `split_xp`, `tier_strength_and_scaled` (progression.json)
// and the drop stream names (loot.json) are this module's too. Replaces the Rust unit tests that only pinned numbers;
// the rules' own tests are in the other files of this folder.
#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <map>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "reference_golden.hpp"
#include "retreat_module_monsters/burst.hpp"
#include "retreat_module_monsters/config.hpp"
#include "retreat_module_monsters/decide.hpp"
#include "retreat_module_monsters/life.hpp"
#include "retreat_module_monsters/special_rules.hpp"

namespace retreat::modules_monsters {
namespace {

using golden::number;
using golden::ulps_apart;
using Json = nlohmann::ordered_json;

// The entries of monsters.json a test reads (the file is a megabyte: a test parses only its own part).
Json golden(std::initializer_list<const char*> keys) {
    return golden::load_keys("monsters.json", keys);
}

// Counts how far the computed numbers drifted: every comparison goes through here.
struct Drift {
    std::int64_t worst = 0;
    int compared = 0;
};

void expect_float(const Json& expected, float actual, Drift& drift, const std::string& what) {
    const float want = number(expected);
    // Trigonometric results (with bits) may be rounding noise around zero; plain values are exact.
    const std::int64_t apart = expected.is_array() && golden::both_zero(want, actual) ? 0 : ulps_apart(want, actual);
    drift.worst = std::max(drift.worst, apart);
    ++drift.compared;
    EXPECT_LE(apart, expected.is_array() ? 4 : 0) << what << ": expected " << want << ", got " << actual;
}

Vec3 vec3_of(const Json& value) {
    return {number(value[0]), number(value[1]), number(value[2])};
}

void expect_vec3(const Json& expected, const Vec3& actual, Drift& drift, const std::string& what) {
    expect_float(expected[0], actual.x, drift, what + ".x");
    expect_float(expected[1], actual.y, drift, what + ".y");
    expect_float(expected[2], actual.z, drift, what + ".z");
}

std::optional<Vec3> optional_vec3(const Json& value) {
    if (value.is_null()) {
        return std::nullopt;
    }
    return vec3_of(value);
}

// The 1500 cases are checked in slices of 100, each a test that reads only its own part of the file.
constexpr std::size_t decide_slice = 100;
constexpr std::size_t decide_total = 1500;

class MonstersDecide : public ::testing::TestWithParam<std::size_t> {};

TEST_P(MonstersDecide, TheBehaviourRuleDecidesAsTheRustOneDid) {
    std::size_t total = 0;
    const Json cases = golden::load_slice("monsters.json", "decide", GetParam() * decide_slice, decide_slice, total);
    ASSERT_EQ(total, decide_total);
    ASSERT_EQ(cases.size(), decide_slice);
    Drift drift;
    int index = static_cast<int>(GetParam() * decide_slice);
    for (const Json& entry : cases) {
        const Json& in = entry.at("senses");
        Senses senses;
        const std::optional<Mode> mode = mode_from_word(in.at("mode").get<std::string>());
        ASSERT_TRUE(mode.has_value()) << "unknown mode word in case " << index;
        senses.mode = *mode;
        senses.timer = in.at("timer").get<std::uint32_t>();
        senses.position = vec3_of(in.at("position"));
        senses.home = vec3_of(in.at("home"));
        senses.target = optional_vec3(in.at("target"));
        senses.reach = in.at("reach").get<float>();
        senses.leash = in.at("leash").get<float>();
        senses.windup_ticks = in.at("windup_ticks").get<std::uint32_t>();
        senses.recover_ticks = in.at("recover_ticks").get<std::uint32_t>();
        senses.notice_ticks = in.at("notice_ticks").get<std::uint32_t>();
        if (!in.at("keep_distance").is_null()) {
            senses.keep_distance = in.at("keep_distance").get<float>();
        }
        senses.commit_aim = in.at("commit_aim").get<bool>();
        senses.cooling = in.at("cooling").get<bool>();
        if (!in.at("special").is_null()) {
            const Json& special = in.at("special");
            senses.special = SpecialSenses{.min_range = special.at("min_range").get<float>(),
                                           .max_range = special.at("max_range").get<float>(),
                                           .hit_ticks = special.at("hit_ticks").get<std::uint32_t>(),
                                           .recover_ticks = special.at("recover_ticks").get<std::uint32_t>(),
                                           .ready = special.at("ready").get<bool>()};
        }
        const Decision got = decide(senses);
        const Json& want = entry.at("decision");
        const std::string what = "case " + std::to_string(index++);
        EXPECT_EQ(mode_word(got.mode), want.at("mode").get<std::string>()) << what;
        EXPECT_EQ(got.timer, want.at("timer").get<std::uint32_t>()) << what;
        EXPECT_EQ(got.swing, want.at("swing").get<bool>()) << what;
        EXPECT_EQ(got.special_hit, want.at("special_hit").get<bool>()) << what;
        EXPECT_EQ(got.heal, want.at("heal").get<bool>()) << what;
        for (const char* key : {"walk_to", "face"}) {
            const std::optional<Vec3>& actual = std::string(key) == "walk_to" ? got.walk_to : got.face;
            ASSERT_EQ(actual.has_value(), !want.at(key).is_null()) << what << " " << key;
            if (actual) {
                expect_vec3(want.at(key), *actual, drift, what + " " + key);
            }
        }
    }
    EXPECT_EQ(drift.worst, 0) << "the decision's vectors are plain arithmetic: bit for bit (" << drift.compared
                              << " numbers)";
}

INSTANTIATE_TEST_SUITE_P(Slices, MonstersDecide, ::testing::Range<std::size_t>(0, decide_total / decide_slice));

// The specials the generator picks from (its `special` helper).
MonsterSpecial golden_special(float min, float max, std::array<float, 2> cooldown, MonsterSpecialAim aim,
                              std::optional<MonsterSpecialSpots> spots, float stagger) {
    MonsterSpecial special;
    special.damage = 20;
    special.min_range = min;
    special.max_range = max;
    special.hit_seconds = 1.2F;
    special.recover_seconds = 1.0F;
    special.cooldown_seconds = cooldown;
    special.radius = 1.5F;
    special.aim = aim;
    special.spots = spots;
    special.stagger_seconds = stagger;
    return special;
}

std::vector<MonsterSpecial> golden_specials() {
    return {golden_special(4.0F, 10.0F, {8.0F, 12.0F}, MonsterSpecialAim::feet(), std::nullopt, 0.0F),
            golden_special(0.0F, 3.0F, {5.0F, 5.0F}, MonsterSpecialAim::itself(), std::nullopt, 0.0F),
            golden_special(2.0F, 6.0F, {3.0F, 9.0F}, MonsterSpecialAim::ahead(2.5F), std::nullopt, 0.0F)};
}

TEST(MonstersGolden, TheSpecialPickAndItsCooldownDrawsMatch) {
    const Json reference = golden({"pick_special_bands", "pick_special", "special_cooldown_seconds"});
    const std::vector<MonsterSpecial> specials = golden_specials();
    const Json& bands = reference.at("pick_special_bands");
    ASSERT_EQ(bands.size(), specials.size());
    for (std::size_t index = 0; index < specials.size(); ++index) {
        EXPECT_EQ(bands[index][0].get<float>(), specials[index].min_range);
        EXPECT_EQ(bands[index][1].get<float>(), specials[index].max_range);
        EXPECT_EQ(bands[index][2].get<float>(), specials[index].cooldown_seconds[0]);
        EXPECT_EQ(bands[index][3].get<float>(), specials[index].cooldown_seconds[1]);
    }
    ASSERT_EQ(reference.at("pick_special").size(), 400U);
    for (const Json& entry : reference.at("pick_special")) {
        const auto cooldowns = entry.at("cooldowns").get<std::vector<std::uint32_t>>();
        const auto got =
            pick_special(specials, cooldowns, entry.at("gap").get<std::uint32_t>(), number(entry.at("distance")));
        if (entry.at("pick").is_null()) {
            EXPECT_FALSE(got.has_value()) << entry.dump();
        } else {
            ASSERT_TRUE(got.has_value()) << entry.dump();
            EXPECT_EQ(*got, entry.at("pick").get<std::size_t>()) << entry.dump();
        }
    }
    ASSERT_EQ(reference.at("special_cooldown_seconds").size(), 450U);
    Drift drift;
    for (const Json& entry : reference.at("special_cooldown_seconds")) {
        const MonsterSpecial& special = specials.at(entry.at("special").get<std::size_t>());
        expect_float(entry.at("seconds"),
                     special_cooldown_seconds(special, entry.at("name").get<std::string>(),
                                              entry.at("count").get<std::uint32_t>()),
                     drift, entry.dump());
    }
    EXPECT_EQ(drift.worst, 0) << "the cooldown draw is a hash and a lerp: bit for bit";
}

MonsterSpecialAim aim_of(const std::string& debug) {
    if (debug == "Feet") {
        return MonsterSpecialAim::feet();
    }
    if (debug == "Itself") {
        return MonsterSpecialAim::itself();
    }
    // `Ahead { distance: 2.0 }`
    const std::size_t colon = debug.find(':');
    return MonsterSpecialAim::ahead(std::stof(debug.substr(colon + 1)));
}

TEST(MonstersGolden, TheSpotLayoutsAndTheirTimingMatch) {
    const Json reference = golden({"special_spots"});
    ASSERT_EQ(reference.at("special_spots").size(), 150U);
    Drift drift;
    int index = 0;
    for (const Json& entry : reference.at("special_spots")) {
        std::optional<MonsterSpecialSpots> layout;
        if (!entry.at("spots").is_null()) {
            const Json& spots = entry.at("spots");
            layout = MonsterSpecialSpots{.max_marked = spots.at("max_marked").get<std::uint32_t>(),
                                         .extra_per_mark = spots.at("extra_per_mark").get<std::uint32_t>(),
                                         .spacing = spots.at("spacing").get<float>()};
        }
        MonsterSpecial special = golden_special(2.0F, entry.at("max_range").get<float>(), {1.0F, 2.0F},
                                                aim_of(entry.at("aim").get<std::string>()), layout,
                                                entry.at("stagger_seconds").get<float>());
        special.hit_seconds = entry.at("hit_seconds").get<float>();
        const Vec3 feet = vec3_of(entry.at("monster_feet"));
        const Vec3 target = vec3_of(entry.at("target_feet"));
        std::vector<Vec3> players;
        for (const Json& player : entry.at("players_feet")) {
            players.push_back(vec3_of(player));
        }
        const std::string what = "case " + std::to_string(index++);
        const std::vector<Vec3> marks = special_marks(special, feet, target, players);
        ASSERT_EQ(marks.size(), entry.at("marks").size()) << what;
        for (std::size_t at = 0; at < marks.size(); ++at) {
            expect_vec3(entry.at("marks")[at], marks[at], drift, what + " mark");
        }
        const std::vector<Vec3> ordered = spots_in_order(special, feet, marks);
        ASSERT_EQ(ordered.size(), entry.at("spots_in_order").size()) << what;
        for (std::size_t at = 0; at < ordered.size(); ++at) {
            expect_vec3(entry.at("spots_in_order")[at], ordered[at], drift, what + " spot");
            expect_float(entry.at("spot_hit_seconds")[at], spot_hit_seconds(special, at), drift, what + " hit seconds");
        }
        expect_float(entry.at("escape_distance"), escape_distance(ordered, 1.5F, target), drift, what + " escape");
    }
    EXPECT_LE(drift.worst, 4) << drift.compared << " numbers compared";
}

TEST(MonstersGolden, TheHitShapesMatch) {
    const Json reference = golden({"shockwave", "hit_shapes", "shockwave_reaches"});
    const MonsterShockwave wave{.speed = reference.at("shockwave").at("speed").get<float>(),
                                .width = reference.at("shockwave").at("width").get<float>(),
                                .clear_height = reference.at("shockwave").at("clear_height").get<float>(),
                                .color = {1.0F, 1.0F, 1.0F},
                                .opacity = 0.5F};
    ASSERT_EQ(reference.at("hit_shapes").size(), 250U);
    Drift drift;
    int index = 0;
    for (const Json& entry : reference.at("hit_shapes")) {
        const Vec3 feet = vec3_of(entry.at("feet"));
        const Vec3 spot = vec3_of(entry.at("spot"));
        const Vec3 point = vec3_of(entry.at("point"));
        const std::string what = "case " + std::to_string(index++);
        EXPECT_EQ(in_special_box(feet, spot, 4.0F, 2.0F, point), entry.at("in_box_4x2").get<bool>()) << what;
        expect_float(entry.at("box_yaw"), special_box_yaw(feet, spot), drift, what + " yaw");
        EXPECT_EQ(in_burst(point, 2.0F, spot), entry.at("in_burst_r2").get<bool>()) << what;
        const std::optional<float> front = shockwave_front(wave, 7.0F, number(entry.at("since_hit")));
        ASSERT_EQ(front.has_value(), !entry.at("shockwave_front_r7").is_null()) << what;
        if (front) {
            expect_float(entry.at("shockwave_front_r7"), *front, drift, what + " front");
            EXPECT_EQ(shockwave_reaches(wave, spot, *front, point), entry.at("shockwave_reaches").get<bool>()) << what;
        }
    }
    ASSERT_EQ(reference.at("shockwave_reaches").size(), 200U);
    for (const Json& entry : reference.at("shockwave_reaches")) {
        EXPECT_EQ(
            shockwave_reaches(wave, vec3_of(entry.at("spot")), number(entry.at("front")), vec3_of(entry.at("point"))),
            entry.at("reaches").get<bool>())
            << entry.dump();
    }
    EXPECT_LE(drift.worst, 4) << drift.compared << " numbers compared";
}

TEST(MonstersGolden, TheExperienceSplitMatches) {
    const Json reference = golden::load("progression.json");
    ASSERT_EQ(reference.at("split_xp").size(), 250U);
    for (const Json& entry : reference.at("split_xp")) {
        std::map<std::string, std::uint32_t> dealt;
        for (const auto& [who, damage] : entry.at("dealt").items()) {
            dealt.emplace(who, damage.get<std::uint32_t>());
        }
        Json shares = Json::array();
        for (const auto& [who, share] : split_xp(entry.at("xp").get<std::uint32_t>(), dealt)) {
            shares.push_back(Json::array({who, share}));
        }
        EXPECT_EQ(shares, entry.at("shares")) << entry.dump();
    }
}

TEST(MonstersGolden, TheTierStrengthAndScaledAmountsMatch) {
    const Json reference = golden::load("progression.json");
    ASSERT_EQ(reference.at("tier_strength_and_scaled").size(), 48U);
    for (const Json& entry : reference.at("tier_strength_and_scaled")) {
        const float strength = tier_strength(number(entry.at("per_tier")), entry.at("tier").get<std::uint32_t>());
        // A power of the same floats: bit for bit.
        EXPECT_EQ(ulps_apart(strength, number(entry.at("strength"))), 0) << entry.dump();
        Json amounts = Json::array();
        for (const Json& amount : entry.at("amounts")) {
            amounts.push_back(scaled(amount.get<std::uint32_t>(), strength));
        }
        EXPECT_EQ(amounts, entry.at("scaled")) << entry.dump();
    }
}

// The drop of a kill rolls from a stream named by these (the rolls themselves: dungeon_chests' golden test).
TEST(MonstersGolden, TheDropStreamNamesMatch) {
    const Json reference = golden::load("loot.json");
    ASSERT_EQ(reference.at("monster_drops").size(), 128U);
    for (const Json& entry : reference.at("monster_drops")) {
        EXPECT_EQ(entry.at("stream").get<std::string>(), drop_stream);
        EXPECT_EQ(drop_stream_key(entry.at("spot").get<std::string>(), entry.at("life").get<std::uint32_t>()),
                  entry.at("key").get<std::string>());
    }
}

}  // namespace
}  // namespace retreat::modules_monsters
