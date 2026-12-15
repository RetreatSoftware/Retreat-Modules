#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <tuple>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_module_spawner/module.hpp"

// Each test replaces the Rust test of crates/retreat_module_spawner/tests with the same name in CamelCase.
namespace retreat::modules_spawner {
namespace {

struct Harness {
    engine_api::App app;

    engine_api::World& world() {
        return app.world();
    }
    // Empty on success, else the error text.
    std::string run(const std::string& line) {
        const auto result = engine_api::run_command_line(world(), line);
        return result.has_value() ? std::string() : result.error().message;
    }

    explicit Harness(std::uint64_t seed = 0) {
        world().insert_resource(engine_api::SimulationRng::from_seed(seed));
        install_spawner(app);
    }
    // Name and position of every rain box, in name order.
    std::vector<std::tuple<std::string, float, float, float>> boxes() {
        std::vector<std::tuple<std::string, float, float, float>> found;
        world().for_each_named_in_name_order<engine_api::PhysicsBody, engine_api::Transform>(
            [&](engine_api::Entity entity, const engine_api::PhysicsBody&, const engine_api::Transform& transform) {
                if (world().has<RainBox>(entity)) {
                    found.emplace_back(std::string(world().name_of(entity).value_or("")), transform.translation.x,
                                       transform.translation.y, transform.translation.z);
                }
            });
        return found;
    }
};

TEST(Spawner, RainDropsNamedPhysicsBoxesStackedInHeight) {
    Harness game;
    EXPECT_EQ(game.run("spawner.rain 3"), "");
    const auto boxes = game.boxes();
    ASSERT_EQ(boxes.size(), 3U);
    EXPECT_EQ(std::get<0>(boxes[0]), "rain_1");
    EXPECT_EQ(std::get<0>(boxes[2]), "rain_3");
    EXPECT_LT(std::get<2>(boxes[0]), std::get<2>(boxes[1]));
    EXPECT_LT(std::get<2>(boxes[1]), std::get<2>(boxes[2]));
}

TEST(Spawner, ASecondRainContinuesTheNames) {
    Harness game;
    EXPECT_EQ(game.run("spawner.rain 2"), "");
    EXPECT_EQ(game.run("spawner.rain 1"), "");
    const auto boxes = game.boxes();
    ASSERT_EQ(boxes.size(), 3U);
    EXPECT_EQ(std::get<0>(boxes[2]), "rain_3");
}

TEST(Spawner, TheSameSeedDropsTheSameBoxesAndAnotherSeedDoesNot) {
    const auto positions = [](std::uint64_t seed) {
        Harness game(seed);
        EXPECT_EQ(game.run("spawner.rain 4"), "");
        return game.boxes();
    };
    EXPECT_EQ(positions(7), positions(7));
    EXPECT_NE(positions(7), positions(8));
}

TEST(Spawner, CountsOutsideTheAllowedRangeAreErrors) {
    Harness game;
    for (const std::uint32_t count : {0U, max_rain_count + 1}) {
        EXPECT_NE(game.run("spawner.rain " + std::to_string(count)).find("<count> must be from 1 to"),
                  std::string::npos);
    }
    EXPECT_TRUE(game.boxes().empty()) << "a failed command spawns nothing";
}

TEST(Spawner, TheRainActionIsBoundToRAndRunsOneBox) {
    Harness game;
    const auto& actions = game.world().resource<engine_api::InputActions>();
    EXPECT_EQ(actions.keys("rain"), std::vector<engine_api::InputKey>{engine_api::InputKey::R});
    EXPECT_EQ(actions.command_line("rain").value_or(""), "spawner.rain 1");
}

}  // namespace
}  // namespace retreat::modules_spawner
