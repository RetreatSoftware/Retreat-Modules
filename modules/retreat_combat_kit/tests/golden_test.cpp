// Aiming at a point against the Rust build (`migration/reference/combat.json`, `aim_angles`).
#include <gtest/gtest.h>

#include <optional>

#include "reference_golden.hpp"
#include "retreat_combat_kit/aim.hpp"

namespace retreat::combat_kit {
namespace {

using golden::Json;

TEST(AimGolden, TheAnglesMatchRust) {
    const Json reference = golden::load("combat.json");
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
}  // namespace retreat::combat_kit
