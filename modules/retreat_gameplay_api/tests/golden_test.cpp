// The contract's pure rules against the Rust build: `migration/reference/combat.json` (who harms whom, the guard,
// health, damage scaling, view directions, spawn choice, channel interruption) and `timing.json` (seconds to ticks,
// attack delays, pending hits), as the frozen Rust contract computed them
// (migration/reference/dump_source/combat.rs.txt).
#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "reference_golden.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/attack_timing.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/interaction.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/spawn_choice.hpp"
#include "retreat_gameplay_api/stats.hpp"
#include "retreat_gameplay_api/time.hpp"

namespace retreat::gameplay_api {
namespace {

using golden::Json;
using golden::number;

Json combat() {
    return golden::load("combat.json");
}

Json timing() {
    return golden::load("timing.json");
}

Vec3 point(const Json& value) {
    return golden::vec3<Vec3>(value);
}

std::optional<CombatFaction> faction(const Json& value) {
    if (value.is_null()) {
        return std::nullopt;
    }
    return value.get<std::string>() == "Player" ? CombatFaction::player() : CombatFaction::monster();
}

TEST(CombatGolden, WhoMayHarmWhomMatchesRust) {
    const Json reference = combat();
    ASSERT_EQ(reference.at("can_harm").size(), 48U);
    for (const Json& row : reference.at("can_harm")) {
        std::optional<AreaRules> rules;
        if (const Json& area = row.at("area_safe_pvp"); !area.is_null()) {
            rules = AreaRules{
                .safe = area[0].get<bool>(), .pvp = area[1].get<bool>(), .tier = 1, .max_entry_level = std::nullopt};
        }
        EXPECT_EQ(can_harm(faction(row.at("attacker")), *faction(row.at("target")), rules ? &*rules : nullptr,
                           row.at("same_party").get<bool>()),
                  row.at("can_harm").get<bool>())
            << row.dump();
    }
}

TEST(CombatGolden, TheGuardBlocksWhereRustDid) {
    const Json reference = combat();
    ASSERT_EQ(reference.at("guard_blocks").size(), 400U);
    for (const Json& row : reference.at("guard_blocks")) {
        const Guard guard{.raised = row.at("raised").get<bool>(),
                          .arc_degrees = number(row.at("arc_degrees")),
                          .stamina_per_block = 5};
        EXPECT_EQ(guard_blocks(guard, point(row.at("position")), number(row.at("yaw")), point(row.at("from"))),
                  row.at("blocks").get<bool>())
            << row.dump();
    }
}

TEST(CombatGolden, HealthChangesAsRustDid) {
    const Json reference = combat();
    ASSERT_EQ(reference.at("health").size(), 60U);
    for (const Json& sequence : reference.at("health")) {
        Health health = Health::full(sequence.at("full").get<std::uint32_t>());
        for (const Json& step : sequence.at("ops")) {
            const Json& op = step[0];
            const auto name = op[0].get<std::string>();
            Json result = nullptr;
            if (name == "damage") {
                const DamageOutcome outcome = health.apply_damage(op[1].get<std::uint32_t>());
                result = Json::array({outcome.applied, outcome.killed});
            } else if (name == "heal") {
                result = health.heal(op[1].get<std::uint32_t>());
            } else if (name == "set_max") {
                health.set_max(op[1].get<std::uint32_t>());
            } else if (name == "restore") {
                health.restore();
            } else {
                FAIL() << "unknown op " << name;
            }
            EXPECT_EQ(result, step[1]) << sequence.at("case") << " " << step.dump();
            EXPECT_EQ(Json::array({health.current(), health.max()}), step[2])
                << sequence.at("case") << " " << step.dump();
        }
    }
}

TEST(CombatGolden, DamageScalesAsInRust) {
    const Json reference = combat();
    const Json& damages = reference.at("scaled_damage_inputs");
    ASSERT_EQ(damages.size(), 12U);
    ASSERT_EQ(reference.at("scaled_damage").size(), 46U);
    for (const Json& row : reference.at("scaled_damage")) {
        const auto percent = row.at("power_percent").get<std::uint32_t>();
        Json scaled = Json::array();
        for (const Json& damage : damages) {
            scaled.push_back(scaled_damage(damage.get<std::uint32_t>(), percent));
        }
        EXPECT_EQ(scaled, row.at("scaled")) << "power " << percent;
    }
}

TEST(CombatGolden, ViewDirectionsMatchRust) {
    const Json reference = combat();
    ASSERT_EQ(reference.at("view_directions").size(), 165U);
    for (const Json& row : reference.at("view_directions")) {
        const float yaw = number(row.at("yaw"));
        const GroundAxes axes = horizontal_axes(yaw);
        const Vec3 view = view_direction(LookAngles{.yaw = yaw, .pitch = number(row.at("pitch"))});
        const auto expect = [&row](const char* key, const Vec3& actual) {
            const Json& want = row.at(key);
            const std::string what = std::string(key) + " " + row.dump();
            golden::expect_near(want[0], actual.x, what);
            golden::expect_near(want[1], actual.y, what);
            golden::expect_near(want[2], actual.z, what);
        };
        expect("forward", axes.forward);
        expect("right", axes.right);
        expect("view", view);
    }
}

TEST(CombatGolden, TheSpawnPointIsTheOneRustChose) {
    const Json reference = combat();
    ASSERT_EQ(reference.at("choose_spawn_point").size(), 150U);
    for (const Json& row : reference.at("choose_spawn_point")) {
        std::vector<SpawnPoint> points;
        for (const Json& feet : row.at("points")) {
            points.push_back(SpawnPoint{.feet = point(feet), .yaw = 0.0F});
        }
        std::vector<Vec3> occupied;
        for (const Json& feet : row.at("occupied")) {
            occupied.push_back(point(feet));
        }
        const std::optional<std::size_t> chosen = choose_spawn_point(points, occupied);
        EXPECT_EQ(chosen ? Json(*chosen) : Json(nullptr), row.at("chosen")) << row.dump();
    }
}

std::string_view word(ChannelInterruption interruption) {
    switch (interruption) {
        case ChannelInterruption::Moved:
            return "Moved";
        case ChannelInterruption::Hurt:
            return "Hurt";
        case ChannelInterruption::Attacked:
            return "Attacked";
        case ChannelInterruption::Died:
            return "Died";
    }
    return "";
}

TEST(CombatGolden, ChannelsBreakOffAsInRust) {
    const Json reference = combat();
    ASSERT_EQ(reference.at("channel_interruption").size(), 40U);
    for (const Json& row : reference.at("channel_interruption")) {
        const auto result = channel_interruption(Vec2{0.0F, 0.0F}, Vec3{number(row.at("moved")), 1.0F, 0.0F},
                                                 number(row.at("tolerance")), row.at("alive").get<bool>(),
                                                 row.at("hurt").get<bool>(), row.at("attacked").get<bool>());
        EXPECT_EQ(result ? Json(std::string(word(*result))) : Json(nullptr), row.at("interruption")) << row.dump();
    }
}

engine_api::DurationNs tick_of(const Json& reference) {
    return engine_api::DurationNs{reference.at("tick_micros").get<std::int64_t>() * 1000};
}

TEST(TimingGolden, SecondsBecomeTheSameTicks) {
    const Json reference = timing();
    EXPECT_EQ(reference.at("tick_micros").get<std::int64_t>(), 15625);
    ASSERT_EQ(reference.at("ticks_from_seconds").size(), 409U);
    for (const Json& row : reference.at("ticks_from_seconds")) {
        EXPECT_EQ(ticks_from_seconds(number(row[0]), tick_of(reference)), row[1].get<std::uint32_t>()) << row.dump();
    }
}

AttackTiming timing_of(const Json& data) {
    return AttackTiming{.bare_hands = number(data.at("bare_hands")),
                        .one_handed = number(data.at("one_handed")),
                        .two_handed = number(data.at("two_handed")),
                        .bow = number(data.at("bow")),
                        .staff = number(data.at("staff")),
                        .cast_seconds = number(data.at("cast_seconds")),
                        .buff_seconds = number(data.at("buff_seconds"))};
}

std::optional<WeaponStyle> style_of(const Json& value) {
    if (value.is_null()) {
        return std::nullopt;
    }
    const auto name = value.get<std::string>();
    if (name == "OneHanded") {
        return WeaponStyle::OneHanded;
    }
    if (name == "TwoHanded") {
        return WeaponStyle::TwoHanded;
    }
    if (name == "Bow") {
        return WeaponStyle::Bow;
    }
    EXPECT_EQ(name, "Staff");
    return WeaponStyle::Staff;
}

TEST(TimingGolden, AttacksAndAbilitiesLandAfterTheSameDelays) {
    const Json reference = timing();
    const AttackTiming attack = timing_of(reference.at("attack_timing"));
    ASSERT_EQ(reference.at("weapon_delay_ticks").size(), 40U);
    for (const Json& row : reference.at("weapon_delay_ticks")) {
        EXPECT_EQ(
            attack.weapon_delay_ticks(style_of(row.at("style")), number(row.at("attack_seconds")), tick_of(reference)),
            row.at("delay_ticks").get<std::uint32_t>())
            << row.dump();
    }
    ASSERT_EQ(reference.at("ability_delay_ticks").size(), 2U);
    for (const Json& row : reference.at("ability_delay_ticks")) {
        const AbilityLook look = row.at("look").get<std::string>() == "Cast" ? AbilityLook::Cast : AbilityLook::Buff;
        EXPECT_EQ(attack.ability_delay_ticks(look, tick_of(reference)), row.at("delay_ticks").get<std::uint32_t>())
            << row.dump();
    }
}

TEST(TimingGolden, PendingHitsLandOnTheSameTick) {
    const Json reference = timing();
    ASSERT_EQ(reference.at("pending_hit").size(), 15U);
    for (const Json& row : reference.at("pending_hit")) {
        const auto delay = row.at("delay").get<std::uint32_t>();
        PendingHit hit{.ticks_left = delay, .delay_ticks = delay, .view_tick = row.at("view_tick").get<double>()};
        Json lands = Json::array();
        for (std::uint32_t tick = 0; tick < delay + 2; ++tick) {
            lands.push_back(hit.tick());
        }
        EXPECT_EQ(lands, row.at("tick_results")) << row.dump();
        EXPECT_EQ(hit.hit_view_tick(), row.at("hit_view_tick").get<double>()) << row.dump();
    }
}

}  // namespace
}  // namespace retreat::gameplay_api
