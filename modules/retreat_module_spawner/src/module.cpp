#include "retreat_module_spawner/module.hpp"

#include <expected>
#include <string>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/visuals.hpp"

namespace retreat::modules_spawner {

namespace {

// Boxes appear in a square of this half-width around the origin, on x and z.
constexpr float rain_spread = 2.5F;
// Height of the lowest box; each next one starts a step higher.
constexpr float rain_base_height = 4.0F;
constexpr float rain_height_step = 0.6F;
constexpr float min_box_size = 0.25F;
constexpr float max_box_size = 0.5F;

// How many boxes `spawner.rain` has made; names continue from it.
struct RainBoxCount {
    std::uint32_t value = 0;
};

// An entity under the first `rain_<n>` whose name nobody uses yet.
[[nodiscard]] engine_api::Entity spawn_next(engine_api::World& world) {
    std::uint32_t& count = world.resource<RainBoxCount>().value;
    while (true) {
        if (const auto entity = world.spawn_named("rain_" + std::to_string(++count))) {
            return *entity;
        }
    }
}

engine_api::CommandResult rain_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto expected = args.expect_count(1); !expected) {
        return std::unexpected(expected.error());
    }
    const auto count = args.parse<std::uint32_t>(0, "count");
    if (!count) {
        return std::unexpected(count.error());
    }
    if (*count < 1 || *count > max_rain_count) {
        return std::unexpected(args.failure("<count> must be from 1 to " + std::to_string(max_rain_count) + ", got " +
                                            std::to_string(*count)));
    }
    for (std::uint32_t index = 0; index < *count; ++index) {
        const engine_api::Entity entity = spawn_next(world);
        auto& rng = world.resource<engine_api::SimulationRng>().rng;
        const float x = rng.range_f32(-rain_spread, rain_spread).value_or(0.0F);
        const float z = rng.range_f32(-rain_spread, rain_spread).value_or(0.0F);
        const float size = rng.range_f32(min_box_size, max_box_size).value_or(min_box_size);
        const float y = rain_base_height + static_cast<float>(index) * rain_height_step;
        world.add<RainBox>(entity);
        world.add<engine_api::PhysicsBody>(entity, engine_api::PhysicsBody::dynamic_cube(size));
        world.add<engine_api::Transform>(entity, engine_api::Transform{.translation = {x, y, z}});
        world.add<engine_api::BoxVisual>(
            entity, engine_api::BoxVisual{.size = {size, size, size}, .color = {0.25F, 0.55F, 0.95F}});
    }
    return engine_api::CommandOutcome::proceed();
}

}  // namespace

void install_spawner(engine_api::App& app) {
    app.world().init_resource<RainBoxCount>();
    engine_api::register_command(app, "spawner.rain", "spawner.rain <count>", &rain_command);
    engine_api::register_action(
        app, {.id = "rain", .command_line = "spawner.rain 1", .default_keys = {engine_api::InputKey::R}});
}

}  // namespace retreat::modules_spawner
