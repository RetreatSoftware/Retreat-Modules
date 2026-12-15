// A minimal app with the extraction_portals module and the Rust test's two-area map (port of tests/extraction_portals
// helpers).
#pragma once

#include <gtest/gtest.h>

#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net_interest.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/interaction.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_module_extraction_portals/module.hpp"

namespace retreat::modules_extraction_portals::testing {

namespace api = engine_api;
using gameplay_api::Vec3;

// Ticks of the default 4 s channel at 64 ticks a second.
inline constexpr int channel_ticks = 256;

inline gameplay_api::Area make_area(const std::string& id, bool safe, gameplay_api::Vec2 min, gameplay_api::Vec2 max) {
    return {.id = {id},
            .name = safe ? "City" : "Dungeon",
            .rules = {.safe = safe, .pvp = !safe, .tier = safe ? 0U : 1U, .max_entry_level = std::nullopt},
            .min = min,
            .max = max,
            .home = safe};
}

// The Rust tests' `quick` config: a check every second, a lifetime longer than the channel.
inline ExtractionPortalsConfig quick(std::uint32_t chance) {
    ExtractionPortalsConfig config;
    config.check_seconds = 1.0F;
    config.open_chance_percent = chance;
    config.lifetime_seconds = 30.0F;
    return config;
}

inline void insert_map(api::World& world) {
    world.insert_resource(
        gameplay_api::MapAreas{.areas = {make_area("city", true, {-40.0F, -40.0F}, {40.0F, 40.0F}),
                                         make_area("dungeon", false, {460.0F, -40.0F}, {540.0F, 40.0F})}});
    world.resource<gameplay_api::SpawnPoints>().points = {{.feet = {0.0F, 0.0F, 8.0F}, .yaw = 0.0F}};
    world.insert_resource(gameplay_api::ExtractionSpots{.spots = {{.name = "west", .feet = {470.0F, 0.0F, 0.0F}},
                                                                  {.name = "middle", .feet = {500.0F, 0.0F, 0.0F}},
                                                                  {.name = "east", .feet = {530.0F, 0.0F, 0.0F}}}});
}

class PortalApp {
public:
    explicit PortalApp(const ExtractionPortalsConfig& config = quick(0)) {
        app.insert_resource(config);
        app.insert_resource(api::SimulationRng::from_seed(5));
        install_extraction_portals(app);
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value());
        insert_map(app.world());
        app.world().insert_resource(gameplay_api::SoloPlayer{.player = gameplay_api::PlayerId{.value = 0}});
    }

    // Ada (player 0) standing in the dungeon at `x`.
    api::Entity character(float x) {
        const auto entity = app.world().spawn_named("ada");
        EXPECT_TRUE(entity.has_value());
        const api::Entity body = entity.value_or(api::Entity{});
        app.world().add<gameplay_api::PlayerId>(body, gameplay_api::PlayerId{.value = 0});
        app.world().add<gameplay_api::PlayingCharacter>(
            body, gameplay_api::PlayingCharacter{.id = {"ada-1"}, .name = "Ada", .account = {"ada"}});
        app.world().add<api::Transform>(body, api::Transform{.translation = {x, 0.9F, 0.0F}});
        app.world().add<gameplay_api::InArea>(body, gameplay_api::InArea{.area = {"dungeon"}});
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
    // Presses `extraction.use` and waits out the whole channel.
    void extract() {
        ok("extraction.use");
        ticks(channel_ticks);
    }
    void put(api::Entity body, float x) {
        app.world().add<api::Transform>(body, api::Transform{.translation = {x, 0.9F, 0.0F}});
    }
    [[nodiscard]] bool has_teleport(api::Entity body) {
        return app.world().has<api::PhysicsTeleport>(body);
    }
    [[nodiscard]] std::optional<gameplay_api::Channel> channel_of(api::Entity body) {
        const auto* channel = app.world().try_get<const gameplay_api::Channel>(body);
        return channel == nullptr ? std::nullopt : std::optional(*channel);
    }
    [[nodiscard]] std::string area_of(api::Entity body) {
        const auto* in_area = app.world().try_get<const gameplay_api::InArea>(body);
        return in_area == nullptr ? std::string{} : in_area->area.value;
    }
    // The open portals: spot, position, whether zone-wide.
    struct Seen {
        std::string spot;
        Vec3 at;
        bool zone_wide;
    };
    [[nodiscard]] std::vector<Seen> portals() {
        const auto open_now = open_portals(app.world());
        std::vector<Seen> found;
        found.reserve(open_now.size());
        for (const auto& open : open_now) {
            EXPECT_TRUE(app.world().has<gameplay_api::MapMarker>(open.entity));
            found.push_back(
                {.spot = open.portal.spot, .at = open.at, .zone_wide = app.world().has<api::NetZoneWide>(open.entity)});
        }
        return found;
    }
    [[nodiscard]] std::size_t announcements() {
        std::size_t count = 0;
        app.world().for_each_unordered<const gameplay_api::Announcement>(
            [&](api::Entity, const gameplay_api::Announcement&) { ++count; });
        return count;
    }
    // The sound ids and places asked for since the last call.
    [[nodiscard]] std::vector<std::pair<std::string, std::optional<Vec3>>> heard() {
        auto& events = app.world().resource<api::SoundEvents>();
        std::vector<std::pair<std::string, std::optional<Vec3>>> found;
        found.reserve(events.requests.size());
        for (const auto& event : events.requests) {
            found.emplace_back(event.id, event.at ? std::optional<Vec3>(event.at->position) : std::nullopt);
        }
        events.requests.clear();
        return found;
    }

    api::App app;
};

}  // namespace retreat::modules_extraction_portals::testing
