// The apps the tests of `player_spawn` run: only the module and the contract (no physics engine, no network).
#pragma once

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_module_player_spawn/config.hpp"
#include "retreat_module_player_spawn/module.hpp"

namespace retreat::modules_player_spawn::test {

namespace api = engine_api;
using gameplay_api::PlayerId;
using gameplay_api::PlayingCharacter;
using gameplay_api::SpawnPoint;
using gameplay_api::Vec3;

struct Fixture {
    api::App app;

    explicit Fixture(PlayerSpawnConfig config = {}, bool records = false) {
        app.world().insert_resource(config);
        if (records) {
            app.world().insert_resource(engine_store::RecordStore::in_memory());
        }
        install_player_spawn(app);
        app.world().resource<gameplay_api::SpawnPoints>().points = {{.feet = {0.0F, 0.0F, 20.0F}, .yaw = 1.0F},
                                                                    {.feet = {0.0F, 0.0F, -20.0F}, .yaw = -1.0F}};
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value());
    }

    [[nodiscard]] api::World& world() {
        return app.world();
    }
    void tick() {
        app.run_fixed_tick();
    }
    // The error text of a command line, or nothing when it succeeded.
    [[nodiscard]] std::string error_of(std::string_view line) {
        const auto result = api::run_command_line(world(), line);
        return result ? std::string() : result.error().message;
    }
    void ok(std::string_view line) {
        EXPECT_EQ(error_of(line), "") << line;
    }
    void joined(std::uint32_t client_id) {
        world().resource<api::TickMessages<api::NetClientJoined>>().write({.client_id = client_id});
    }
    void left(std::uint32_t client_id) {
        world().resource<api::TickMessages<api::NetClientLeft>>().write({.client_id = client_id});
    }
};

inline gameplay_api::Area area(const std::string& id, bool safe, float min_x, float max_x, bool home) {
    return {.id = {.value = id},
            .name = id,
            .rules = {.safe = safe, .pvp = !safe, .tier = safe ? 0U : 1U, .max_entry_level = std::nullopt},
            .min = {min_x, -30.0F},
            .max = {max_x, 30.0F},
            .home = home};
}

inline gameplay_api::MapAreas city() {
    return {.areas = {area("city", true, -30.0F, 30.0F, true)}};
}

inline PlayingCharacter bob() {
    return {.id = {.value = "alice-1"}, .name = "Bob", .account = {.value = "alice"}};
}

// Saved characters (`spawn_on_join: false`, the crawler).
struct Crawler : Fixture {
    explicit Crawler(float autosave_seconds = 30.0F)
        : Fixture({.spawn_on_join = false, .autosave_seconds = autosave_seconds}, true) {
        world().insert_resource(city());
    }

    void enter(std::uint32_t player) {
        gameplay_api::write_message(world(),
                                    gameplay_api::CharacterEntered{.player = {.value = player}, .character = bob()});
        tick();
    }
    // The one played body that is not leaving.
    [[nodiscard]] api::Entity body() {
        std::vector<api::Entity> found;
        world().for_each_named_in_name_order<const PlayingCharacter>([&](api::Entity entity, const PlayingCharacter&) {
            if (!world().has<api::RemovePhysicsBody>(entity)) {
                found.push_back(entity);
            }
        });
        EXPECT_EQ(found.size(), 1U) << "one played character";
        return found.empty() ? api::Entity{} : found.front();
    }
    // Bob's saved place as JSON text, "" when nothing was saved.
    [[nodiscard]] std::string saved() {
        const auto read =
            world().resource<engine_store::RecordStore>().read({.owner = "character/alice-1", .part = "player_spawn"});
        if (!read.has_value() || !read->has_value()) {
            return "";
        }
        return (*read)->data.dump();
    }
};

}  // namespace retreat::modules_player_spawn::test
