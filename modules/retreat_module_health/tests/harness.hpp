// A minimal app that runs fixed ticks one at a time (port of tests/health/harness.rs).
#pragma once

#include <gtest/gtest.h>

#include <cstdint>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/damage.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_module_health/module.hpp"

namespace retreat::modules_health::testing {

using gameplay_api::Vec3;

// Ticks of the default 64 Hz clock in the default delays.
inline constexpr std::uint32_t protection_ticks = 64;
inline constexpr std::uint32_t respawn_ticks = 192;

// Messages live one tick, so they are copied here as they are written.
struct Seen {
    std::vector<gameplay_api::DamageApplied> applied;
    std::vector<gameplay_api::PlayerDied> died;
    std::vector<gameplay_api::PlayerRespawned> respawned;
};

inline void record(engine_api::World& world) {
    Seen& seen = world.resource<Seen>();
    for (const auto& message : gameplay_api::read_messages<gameplay_api::DamageApplied>(world)) {
        seen.applied.push_back(message);
    }
    for (const auto& message : gameplay_api::read_messages<gameplay_api::PlayerDied>(world)) {
        seen.died.push_back(message);
    }
    for (const auto& message : gameplay_api::read_messages<gameplay_api::PlayerRespawned>(world)) {
        seen.respawned.push_back(message);
    }
}

class HealthApp {
public:
    explicit HealthApp(const HealthConfig& config = {}) {
        app.insert_resource(config);
        install_health(app);
        app.world().init_resource<Seen>();
        app.add_system(
            engine_api::Schedule::FixedUpdate,
            engine_api::system_desc("test.record", &record, {std::string(gameplay_api::gameplay_respawned_set)}));
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value());
        auto& points = app.world().resource<gameplay_api::SpawnPoints>().points;
        for (const auto& [x, z] : {std::pair{0.0F, 20.0F}, std::pair{0.0F, -20.0F}, std::pair{20.0F, 0.0F}}) {
            points.push_back(gameplay_api::SpawnPoint{.feet = {x, 0.0F, z}, .yaw = 0.0F});
        }
    }

    // The error text of a command line; empty when it succeeded.
    [[nodiscard]] std::string error_of(const std::string& line) {
        const auto result = engine_api::run_command_line(app.world(), line);
        return result ? std::string{} : result.error().message;
    }

    void ok(const std::string& line) {
        EXPECT_EQ(error_of(line), "") << line;
    }

    void ticks(std::uint32_t count) {
        for (std::uint32_t index = 0; index < count; ++index) {
            app.run_fixed_tick();
        }
    }

    // Dummies 1..=count whose spawn protection is over.
    void ready_players(std::uint32_t count) {
        for (std::uint32_t id = 1; id <= count; ++id) {
            ok(std::format("health.add_dummy {}", id));
        }
        ticks(protection_ticks + 1);
    }

    [[nodiscard]] engine_api::Entity player(std::uint32_t id) {
        const auto found = app.world().find_by_name(gameplay_api::player_entity_name({.value = id}));
        EXPECT_TRUE(found.has_value()) << "player " << id;
        return found.value_or(engine_api::Entity{});
    }

    [[nodiscard]] Vec3 position(std::uint32_t id) {
        return app.world().get<const engine_api::Transform>(player(id)).translation;
    }

    [[nodiscard]] Seen take_seen() {
        return std::exchange(app.world().resource<Seen>(), Seen{});
    }

    engine_api::App app;
};

}  // namespace retreat::modules_health::testing
