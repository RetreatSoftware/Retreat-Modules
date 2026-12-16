// The rocket blast against the Rust build: `migration/reference/combat.json` (`launcher`, `blast_damage`,
// `blast_body_distance`).
#include <gtest/gtest.h>

#include "reference_golden.hpp"
#include "retreat_module_projectile_launcher/config.hpp"
#include "retreat_module_projectile_launcher/flight.hpp"

namespace retreat::modules_projectile_launcher {
namespace {

using golden::Json;
using golden::number;

TEST(BlastGolden, TheDefaultLauncherAndItsFalloffMatchRust) {
    const Json reference = golden::load("combat.json");
    const Json& launcher = reference.at("launcher");
    const LauncherConfig config;
    const gameplay_api::CharacterSize size;
    EXPECT_EQ(config.damage, launcher.at("damage").get<std::uint32_t>());
    EXPECT_EQ(config.edge_damage, launcher.at("edge_damage").get<std::uint32_t>());
    EXPECT_EQ(config.blast_radius, number(launcher.at("blast_radius")));
    EXPECT_EQ(size.radius, number(launcher.at("character_radius")));
    EXPECT_EQ(size.height, number(launcher.at("character_height")));
    ASSERT_EQ(reference.at("blast_damage").size(), 321U);
    for (const Json& row : reference.at("blast_damage")) {
        EXPECT_EQ(blast_damage(config, number(row[0])), row[1].get<std::uint32_t>()) << row.dump();
    }
    ASSERT_EQ(reference.at("blast_body_distance").size(), 200U);
    for (const Json& row : reference.at("blast_body_distance")) {
        const float distance = distance_to_body(golden::vec3<gameplay_api::Vec3>(row.at("point")),
                                                golden::vec3<gameplay_api::Vec3>(row.at("center")), size);
        golden::expect_near(row.at("distance"), distance, row.dump());
        EXPECT_EQ(blast_damage(config, distance), row.at("blast_damage").get<std::uint32_t>()) << row.dump();
    }
}

}  // namespace
}  // namespace retreat::modules_projectile_launcher
