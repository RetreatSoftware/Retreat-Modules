// A minimal app with the gates module and the Rust tests' map and config (port of tests/gates/main.rs helpers).
#pragma once

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_module_gates/module.hpp"

namespace retreat::modules_gates::testing {

namespace api = engine_api;

inline constexpr int ticks_per_second = 64;

inline gameplay_api::Area make_area(const std::string& id, float x, bool safe, std::uint32_t tier) {
    return {.id = {id},
            .name = id,
            .rules = {.safe = safe, .pvp = !safe, .tier = tier, .max_entry_level = std::nullopt},
            .min = {x - 40.0F, -40.0F},
            .max = {x + 40.0F, 40.0F},
            .home = safe};
}

inline GatesConfig test_config() {
    GatesConfig config;
    config.slots = {{.dungeon = {"dungeon_e"}, .rank = gameplay_api::GateRank::E},
                    {.dungeon = {"dungeon_d"}, .rank = gameplay_api::GateRank::D}};
    config.spots = {{.name = "north", .feet = {0.0F, 0.0F, -20.0F}},
                    {.name = "south", .feet = {10.0F, 0.0F, -20.0F}},
                    {.name = "east", .feet = {20.0F, 0.0F, -20.0F}}};
    config.spawn_every_seconds = 1.0F;
    config.first_gate = FirstGate{.dungeon = "dungeon_e", .spot = "north"};
    config.lifetime_seconds = 10.0F;
    config.close_after_clear_seconds = 2.0F;
    config.misjudge_one_in = 0;
    return config;
}

inline gameplay_api::MapAreas test_areas() {
    return {.areas = {make_area("city", 0.0F, true, 0), make_area("dungeon_e", 500.0F, false, 1),
                      make_area("dungeon_d", 700.0F, false, 2)}};
}

inline void insert_map(api::World& world) {
    world.insert_resource(test_areas());
    world.resource<gameplay_api::SpawnPoints>().points = {{.feet = {0.0F, 0.0F, 8.0F}, .yaw = 0.0F}};
}

}  // namespace retreat::modules_gates::testing
