// A minimal app with the hidden_doors module, the Rust test's map (a 1 x 3 x 4 m wall at x 10 in the dungeon) and a
// character (port of the helpers in tests/hidden_doors/main.rs).
#pragma once

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/intangible.hpp"
#include "retreat_engine_api/net_interest.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/interaction.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_hidden_doors/module.hpp"

namespace retreat::modules_hidden_doors::testing {

namespace api = engine_api;

// The wall's middle: a 1 x 3 x 4 m box standing on the floor at x 10 in the dungeon.
inline constexpr Vec3 wall_at{10.0F, 1.5F, 0.0F};
inline constexpr Vec3 wall_half{0.5F, 1.5F, 2.0F};
// Ticks of the 1 s channel and the 1 s roll at 64 ticks a second.
inline constexpr int second = 64;
// Feet 0.8 m west of the wall's west face (x 9.5).
inline constexpr Vec3 near_wall{8.7F, 0.0F, 0.5F};

inline HiddenDoor secret_wall() {
    return HiddenDoor{.piece = "secret_wall",
                      .reach = 1.5F,
                      .channel_seconds = 1.0F,
                      .roll_direction = {0.0F, 0.0F, 1.0F},
                      .roll_distance = 4.0F,
                      .roll_seconds = 1.0F};
}

inline HiddenDoorsConfig config() {
    HiddenDoorsConfig made;
    made.doors = {secret_wall()};
    made.open_sound = gameplay_api::SoundCue{.path = "sounds/rumble.ogg", .volume = 1.0F};
    return made;
}

inline gameplay_api::Area make_area(const std::string& id, bool safe, gameplay_api::Vec2 min, gameplay_api::Vec2 max) {
    return {.id = {id},
            .name = safe ? "City" : "Dungeon",
            .rules = {.safe = safe, .pvp = !safe, .tier = safe ? 0U : 1U, .max_entry_level = std::nullopt},
            .min = min,
            .max = max,
            .home = safe};
}

// Installs the module and the map (a city west, the dungeon around the wall); the piece exists and the door entity is
// spawned after one tick.
class DoorApp {
public:
    explicit DoorApp(const HiddenDoorsConfig& made = config(), bool with_piece = true) {
        app.insert_resource(made);
        app.insert_resource(api::SimulationRng::from_seed(5));
        install_hidden_doors(app);
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value());
        api::World& world = app.world();
        world.insert_resource(gameplay_api::SoloPlayer{.player = gameplay_api::PlayerId{.value = 0}});
        world.insert_resource(
            gameplay_api::MapAreas{.areas = {make_area("city", true, {-140.0F, -40.0F}, {-60.0F, 40.0F}),
                                             make_area("dungeon", false, {-40.0F, -40.0F}, {40.0F, 40.0F})}});
        if (with_piece) {
            add_piece("secret_wall");
        }
        tick();
    }

    // The map piece, as the arena module makes it.
    api::Entity add_piece(const std::string& piece) {
        const auto made = app.world().spawn_named(piece_entity_name(piece));
        EXPECT_TRUE(made.has_value());
        const api::Entity entity = made.value_or(api::Entity{});
        app.world().add<api::PhysicsBody>(entity, api::PhysicsBody{.kind = api::PhysicsBodyKind::Fixed,
                                                                   .shape = api::PhysicsShape::cuboid(wall_half)});
        app.world().add<api::Transform>(entity, api::Transform{.translation = wall_at});
        return entity;
    }

    // Ada (player 0) with her feet at `feet`.
    api::Entity character(Vec3 feet) {
        const auto made = app.world().spawn_named("ada");
        EXPECT_TRUE(made.has_value());
        const api::Entity body = made.value_or(api::Entity{});
        app.world().add<gameplay_api::PlayerId>(body, gameplay_api::PlayerId{.value = 0});
        app.world().add<api::Transform>(
            body, api::Transform{.translation = app.world().resource<gameplay_api::CharacterSize>().center(feet)});
        app.world().add<gameplay_api::LookAngles>(body);
        return body;
    }

    void tick() {
        app.run_fixed_tick();
    }
    void ticks(int count) {
        for (int i = 0; i < count; ++i) {
            tick();
        }
    }
    [[nodiscard]] std::string run(const std::string& line) {
        const auto result = api::run_command_line(app.world(), line);
        return result ? std::string{} : result.error().message;
    }
    void ok(const std::string& line) {
        EXPECT_EQ(run(line), "") << line;
    }
    [[nodiscard]] HiddenDoorState door_state() {
        const auto found = app.world().find_by_name(door_entity_name("secret_wall"));
        EXPECT_TRUE(found.has_value());
        return app.world().get<HiddenDoorState>(found.value_or(api::Entity{}));
    }
    [[nodiscard]] api::Entity piece() {
        const auto found = app.world().find_by_name(piece_entity_name("secret_wall"));
        EXPECT_TRUE(found.has_value());
        return found.value_or(api::Entity{});
    }
    [[nodiscard]] bool is_intangible() {
        return app.world().has<api::Intangible>(piece());
    }
    [[nodiscard]] std::optional<std::string> notice(api::Entity body) {
        const auto* found = app.world().try_get<const gameplay_api::ChannelNotice>(body);
        return found == nullptr ? std::nullopt : std::optional(found->text);
    }
    [[nodiscard]] std::optional<gameplay_api::Channel> channel(api::Entity body) {
        const auto* found = app.world().try_get<const gameplay_api::Channel>(body);
        return found == nullptr ? std::nullopt : std::optional(*found);
    }

    api::App app;
};

}  // namespace retreat::modules_hidden_doors::testing
