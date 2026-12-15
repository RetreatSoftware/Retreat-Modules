// A minimal app with the areas module and the Rust test's two-area map (port of tests/areas/main.rs helpers).
#pragma once

#include <gtest/gtest.h>

#include <string>
#include <utility>

#include "retreat_engine_api/art_zones.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/map_zones.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_module_areas/module.hpp"

namespace retreat::modules_areas::testing {

using gameplay_api::Vec3;

inline gameplay_api::AreaRules rules(bool safe) {
    return {.safe = safe, .pvp = !safe, .tier = safe ? 0U : 1U, .max_entry_level = std::nullopt};
}

// A city (home) around the origin and a cave 100 m east.
inline gameplay_api::MapAreas two_areas() {
    return {.areas = {{.id = {"city"},
                       .name = "City",
                       .rules = rules(true),
                       .min = {-10.0F, -10.0F},
                       .max = {10.0F, 10.0F},
                       .home = true},
                      {.id = {"cave"},
                       .name = "Cave",
                       .rules = rules(false),
                       .min = {90.0F, -10.0F},
                       .max = {110.0F, 10.0F},
                       .home = false}}};
}

class AreasApp {
public:
    explicit AreasApp(const AreasConfig& config = {}) {
        app.insert_resource(config);
        // The engine declares these sets (physics and art contracts); this app has no engine.
        app.declare_set(engine_api::Schedule::Update, engine_api::set_desc(std::string(engine_api::art_zone_set)));
        install_areas(app);
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value());
        app.world().insert_resource(two_areas());
        app.world().resource<gameplay_api::SpawnPoints>().points = {{.feet = {0.0F, 0.0F, 5.0F}, .yaw = 0.0F},
                                                                    {.feet = {100.0F, 0.0F, 0.0F}, .yaw = 1.0F}};
    }

    engine_api::Entity character(std::uint32_t id, Vec3 feet) {
        const gameplay_api::CharacterSize size = app.world().resource<const gameplay_api::CharacterSize>();
        const auto entity = app.world().spawn_named(gameplay_api::player_entity_name({.value = id}));
        EXPECT_TRUE(entity.has_value());
        const engine_api::Entity made = entity.value_or(engine_api::Entity{});
        app.world().add<gameplay_api::PlayerId>(made, gameplay_api::PlayerId{.value = id});
        app.world().add<gameplay_api::LookAngles>(made);
        app.world().add<engine_api::Transform>(made, engine_api::Transform{.translation = size.center(feet)});
        return made;
    }

    engine_api::Entity floor(const std::string& name, Vec3 at) {
        const auto entity = app.world().spawn_named(name);
        EXPECT_TRUE(entity.has_value());
        const engine_api::Entity made = entity.value_or(engine_api::Entity{});
        app.world().add<engine_api::Transform>(made, engine_api::Transform{.translation = at});
        app.world().add<engine_api::PhysicsBody>(
            made, engine_api::PhysicsBody{.kind = engine_api::PhysicsBodyKind::Fixed,
                                          .shape = engine_api::PhysicsShape::cuboid({10.0F, 0.5F, 10.0F})});
        return made;
    }

    void tick() {
        app.run_fixed_tick();
    }
    void frame() {
        app.run_schedule(engine_api::Schedule::Update);
    }

    [[nodiscard]] std::string error_of(const std::string& line) {
        const auto result = engine_api::run_command_line(app.world(), line);
        return result ? std::string{} : result.error().message;
    }

    [[nodiscard]] std::string area_of(engine_api::Entity entity) {
        const auto* in_area = app.world().try_get<const gameplay_api::InArea>(entity);
        return in_area == nullptr ? std::string{} : in_area->area.value;
    }

    engine_api::App app;
};

}  // namespace retreat::modules_areas::testing
