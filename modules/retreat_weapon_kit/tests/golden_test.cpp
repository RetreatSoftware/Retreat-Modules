// The arena weapons and stack inventory against the Rust build: `migration/reference/arena_rules.json` (`weapons`,
// `stack_inventory`), and the kit's own `aim_angles` against `combat.json`'s.
#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <set>
#include <string>

#include "reference_golden.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_weapon_kit/inventory.hpp"
#include "retreat_weapon_kit/player.hpp"
#include "retreat_weapon_kit/rules.hpp"
#include "retreat_weapon_kit/trigger.hpp"

namespace retreat::weapon_kit {
namespace {

using gameplay_api::AmmoSource;
using gameplay_api::Inventory;
using gameplay_api::ItemCatalog;
using gameplay_api::ItemKind;
using gameplay_api::WeaponKind;
using golden::Json;

// The generator's three items.
ItemCatalog catalog() {
    return ItemCatalog{
        .items = {
            {.id = {"rifle_ammo"}, .name = "Rifle ammo", .kind = ItemKind::ammo(WeaponKind::Rifle), .max_count = 90},
            {.id = {"kit"}, .name = "Health kit", .kind = ItemKind::heal(40), .max_count = 3},
            {.id = {"rockets"}, .name = "Rockets", .kind = ItemKind::ammo(WeaponKind::Launcher), .max_count = 12}}};
}

Json optional_json(std::optional<std::uint32_t> value) {
    return value ? Json(*value) : Json(nullptr);
}

Json state_of(const gameplay_api::WeaponStatus& weapon, std::uint32_t cooldown) {
    return Json::array({weapon.ammo, weapon.magazine, weapon.reload_ticks_left, cooldown});
}

TEST(WeaponsGolden, FiringAndReloadingMatchRust) {
    const Json reference = golden::load_keys("arena_rules.json", {"weapons"});
    const ItemCatalog items = catalog();
    ASSERT_EQ(reference.at("weapons").size(), 80U);
    // The generator drew the intervals and reload times from these (WeaponTicks::of at 64 Hz).
    const engine_api::DurationNs tick{15'625'000};
    std::set<std::uint32_t> intervals;
    std::set<std::uint32_t> reloads;
    for (const float interval : {0.1F, 0.125F, 0.9F}) {
        intervals.insert(WeaponTicks::of(interval, 1.0F, tick).fire_interval);
    }
    for (const float reload : {0.5F, 1.5F, 2.0F}) {
        reloads.insert(WeaponTicks::of(1.0F, reload, tick).reload);
    }
    std::set<std::uint32_t> seen_intervals;
    std::set<std::uint32_t> seen_reloads;
    for (std::size_t index = 0; index < reference.at("weapons").size(); ++index) {
        const Json& sequence = reference.at("weapons")[index];
        const WeaponTicks ticks{.fire_interval = sequence.at("fire_interval_ticks").get<std::uint32_t>(),
                                .reload = sequence.at("reload_ticks").get<std::uint32_t>()};
        seen_intervals.insert(ticks.fire_interval);
        seen_reloads.insert(ticks.reload);
        const bool limited = sequence.at("reserve_limited").get<bool>();
        Inventory inventory(4);
        if (limited) {
            inventory.add(items.items[0], sequence.at("reserve_start").get<std::uint32_t>());
        }
        auto weapon = loaded(WeaponKind::Rifle, sequence.at("magazine").get<std::uint32_t>());
        std::uint32_t cooldown = 0;
        AmmoSource source{.inventory = limited ? &inventory : nullptr, .catalog = &items, .weapon = WeaponKind::Rifle};
        for (const Json& op : sequence.at("ops")) {
            const std::string what = "case " + std::to_string(index) + " " + op.dump();
            const auto name = op[0].get<std::string>();
            if (name == "advance") {
                for (std::uint32_t n = 0; n < op[1].get<std::uint32_t>(); ++n) {
                    advance_weapon(weapon, cooldown, ticks, op[2].get<bool>(), source);
                }
                EXPECT_EQ(optional_json(source.reserve()), op[3]) << what;
                ASSERT_EQ(state_of(weapon, cooldown), op[4]) << what;
                continue;
            }
            ASSERT_TRUE(name == "fire" || name == "reload") << what;
            const bool done = name == "fire" ? try_fire(weapon, cooldown, ticks, source)
                                             : try_reload(weapon, ticks, source.reserve());
            EXPECT_EQ(done, op[1].get<bool>()) << what;
            EXPECT_EQ(optional_json(source.reserve()), op[2]) << what;
            ASSERT_EQ(state_of(weapon, cooldown), op[3]) << what;
            EXPECT_EQ(
                ready_to_send(weapon, cooldown, op[4].at("ticks_until_run").get<std::uint32_t>(), source.reserve()),
                op[4].at("ready_to_send").get<bool>())
                << what;
        }
    }
    EXPECT_EQ(seen_intervals, intervals);
    EXPECT_EQ(seen_reloads, reloads);
}

TEST(WeaponsGolden, TheStackInventoryMatchesRust) {
    const Json reference = golden::load_keys("arena_rules.json", {"stack_inventory"});
    const ItemCatalog items = catalog();
    ASSERT_EQ(reference.at("stack_inventory").size(), 60U);
    for (const Json& sequence : reference.at("stack_inventory")) {
        Inventory inventory(sequence.at("slots").get<std::uint32_t>());
        for (const Json& op : sequence.at("ops")) {
            const gameplay_api::ItemId id{op[1].get<std::string>()};
            const auto* item = items.get(id);
            ASSERT_NE(item, nullptr);
            const auto count = op[2].get<std::uint32_t>();
            const std::uint32_t done =
                op[0].get<std::string>() == "take" ? inventory.take(id, count) : inventory.add(*item, count);
            Json stacks = Json::array();
            for (const auto& stack : inventory.stacks()) {
                stacks.push_back(Json::array({stack.item.value, stack.count}));
            }
            EXPECT_EQ(done, op[3].get<std::uint32_t>()) << sequence.at("case") << " " << op.dump();
            ASSERT_EQ(stacks, op[4]) << sequence.at("case") << " " << op.dump();
        }
    }
}

TEST(WeaponsGolden, TheWeaponAimMatchesRust) {
    const Json reference = golden::load_keys("combat.json", {"aim_angles"});
    ASSERT_EQ(reference.at("aim_angles").size(), 150U);
    for (const Json& row : reference.at("aim_angles")) {
        const auto aim = aim_angles(golden::vec3<gameplay_api::Vec3>(row.at("eye")),
                                    golden::vec3<gameplay_api::Vec3>(row.at("target")));
        const Json& want = row.at("yaw_pitch");
        ASSERT_EQ(aim.has_value(), !want.is_null()) << row.dump();
        if (aim.has_value()) {
            golden::expect_near(want[0], aim->yaw, "yaw " + row.dump());
            golden::expect_near(want[1], aim->pitch, "pitch " + row.dump());
        }
    }
}

}  // namespace
}  // namespace retreat::weapon_kit
