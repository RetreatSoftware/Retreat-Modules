// An app with only the module and the contract, driven frame by frame.
#pragma once

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <string_view>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/character_motion.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_character_visuals/config.hpp"
#include "retreat_module_character_visuals/module.hpp"

namespace retreat::modules_character_visuals {

struct VisualsApp {
    engine_api::App app;

    explicit VisualsApp(const CharacterVisualsConfig& config = {}) {
        app.insert_resource(config);
        install_character_visuals(app);
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value());
    }

    // One frame of `seconds` of virtual time (the looks are frame systems).
    void frame(double seconds = 1.0 / 64.0) {
        app.world().resource<engine_api::VirtualTime>().advance(static_cast<engine_api::DurationNs>(seconds * 1e9));
        app.run_schedule(engine_api::Schedule::Update);
        app.run_schedule(engine_api::Schedule::PostUpdate);
    }

    engine_api::Entity player(std::uint32_t id, coresdk_math::Vec3 velocity = {}, bool grounded = true) {
        const gameplay_api::PlayerId player_id{.value = id};
        const auto entity = app.world().spawn_named(gameplay_api::player_entity_name(player_id));
        EXPECT_TRUE(entity.has_value());
        app.world().add<gameplay_api::PlayerId>(*entity, player_id);
        app.world().add<engine_api::Transform>(*entity);
        app.world().add<engine_api::PhysicsVelocity>(*entity,
                                                     engine_api::PhysicsVelocity{.linear = velocity, .angular = {}});
        app.world().add<engine_api::CharacterGround>(
            *entity, engine_api::CharacterGround{.grounded = grounded, .normal = {0.0F, 1.0F, 0.0F}});
        return *entity;
    }

    template <class T>
    [[nodiscard]] bool has(engine_api::Entity entity) {
        return app.world().has<T>(entity);
    }

    // Empty on success, else the command's error.
    [[nodiscard]] std::string run(std::string_view line) {
        const auto result = engine_api::run_command_line(app.world(), line);
        return result ? std::string() : result.error().message;
    }

    void ok(std::string_view line) {
        EXPECT_EQ(run(line), "") << line;
    }
};

}  // namespace retreat::modules_character_visuals
