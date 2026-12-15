// A minimal app with the entry_portals module and the Rust test's two-area map (port of tests/entry_portals helpers).
#pragma once

#include <gtest/gtest.h>

#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/interaction.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_module_entry_portals/module.hpp"

namespace retreat::modules_entry_portals::testing {

namespace api = engine_api;
using gameplay_api::Vec3;

inline constexpr Vec3 entrance{505.0F, 0.0F, 0.0F};
// Ticks of a 2 s channel at 64 ticks a second.
inline constexpr int channel_ticks_default = 128;

inline gameplay_api::Area make_area(const std::string& id, bool safe, gameplay_api::Vec2 min, gameplay_api::Vec2 max,
                                    std::optional<std::uint32_t> max_level) {
    return {.id = {id},
            .name = safe ? "City" : "Dungeon",
            .rules = {.safe = safe, .pvp = !safe, .tier = safe ? 0U : 1U, .max_entry_level = max_level},
            .min = min,
            .max = max,
            .home = safe};
}

// Puts the map of the Rust tests into `world`.
inline void insert_map(api::World& world) {
    world.insert_resource(
        gameplay_api::MapAreas{.areas = {make_area("city", true, {-40.0F, -40.0F}, {40.0F, 40.0F}, std::nullopt),
                                         make_area("dungeon", false, {500.0F, -20.0F}, {540.0F, 20.0F}, 9U)}});
    world.resource<gameplay_api::SpawnPoints>().points = {{.feet = {0.0F, 0.0F, 8.0F}, .yaw = 0.0F},
                                                          {.feet = {510.0F, 0.0F, 0.0F}, .yaw = 1.0F},
                                                          {.feet = {520.0F, 0.0F, 5.0F}, .yaw = 1.0F},
                                                          {.feet = {530.0F, 0.0F, -5.0F}, .yaw = 1.0F}};
    world.insert_resource(gameplay_api::EntryPortalSpots{
        .spots = {{.name = "gate", .position = {0.0F, 0.0F, -25.0F}, .radius = 2.0F, .dungeon = {"dungeon"}}}});
    world.insert_resource(
        gameplay_api::DungeonEntrances{.entrances = {{.name = "gate", .feet = entrance, .yaw = 1.0F, .radius = 1.5F}}});
}

class PortalApp {
public:
    explicit PortalApp(const EntryPortalsConfig& config = {}) {
        app.insert_resource(config);
        install_entry_portals(app);
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value());
        insert_map(app.world());
        app.world().insert_resource(gameplay_api::SoloPlayer{.player = gameplay_api::PlayerId{.value = 0}});
    }

    // Ada (player 0) of level `level` standing at `feet`.
    api::Entity ada(Vec3 feet, std::uint32_t level) {
        const auto entity = app.world().spawn_named("ada");
        EXPECT_TRUE(entity.has_value());
        const api::Entity body = entity.value_or(api::Entity{});
        app.world().add<gameplay_api::PlayerId>(body, gameplay_api::PlayerId{.value = 0});
        app.world().add<gameplay_api::PlayingCharacter>(
            body, gameplay_api::PlayingCharacter{.id = {"ada-1"}, .name = "Ada", .account = {"ada"}});
        app.world().add<api::Transform>(body, api::Transform{.translation = {feet.x, feet.y + 0.9F, feet.z}});
        app.world().add<gameplay_api::CharacterLevel>(body, gameplay_api::CharacterLevel{.value = level});
        app.world().add<gameplay_api::LookAngles>(body);
        app.world().add<gameplay_api::InArea>(body, gameplay_api::InArea{.area = {"city"}});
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
    // A command that must succeed.
    void ok(const std::string& line) {
        const auto error = run(line);
        EXPECT_EQ(error, "") << line;
    }
    // Presses `line` and waits out the whole channel.
    void channeled(const std::string& line) {
        ok(line);
        ticks(channel_ticks_default);
    }
    void enter() {
        channeled("portal.enter");
    }
    void leave() {
        channeled("portal.leave");
    }

    // Where `body` was sent (feet), if a teleport waits.
    [[nodiscard]] std::optional<Vec3> sent_to(api::Entity body) {
        const auto* teleport = app.world().try_get<const api::PhysicsTeleport>(body);
        if (teleport == nullptr) {
            return std::nullopt;
        }
        return Vec3{teleport->position.x, teleport->position.y - 0.9F, teleport->position.z};
    }
    // The body stands where it arrived (the physics step would put it there).
    void stand_at_arrival(api::Entity body) {
        const auto* teleport = app.world().try_get<const api::PhysicsTeleport>(body);
        ASSERT_NE(teleport, nullptr);
        const Vec3 to = teleport->position;
        app.world().add<api::Transform>(body, api::Transform{.translation = to});
        app.world().remove<api::PhysicsTeleport>(body);
    }
    void put(api::Entity body, Vec3 feet) {
        app.world().add<api::Transform>(body, api::Transform{.translation = {feet.x, feet.y + 0.9F, feet.z}});
    }
    [[nodiscard]] std::string area_of(api::Entity body) {
        const auto* in_area = app.world().try_get<const gameplay_api::InArea>(body);
        return in_area == nullptr ? std::string{} : in_area->area.value;
    }
    [[nodiscard]] std::optional<gameplay_api::Channel> channel_of(api::Entity body) {
        const auto* channel = app.world().try_get<const gameplay_api::Channel>(body);
        return channel == nullptr ? std::nullopt : std::optional(*channel);
    }
    [[nodiscard]] std::string channel_notice(api::Entity body) {
        const auto* notice = app.world().try_get<const gameplay_api::ChannelNotice>(body);
        return notice == nullptr ? std::string{} : notice->text;
    }
    // The arrival announcements this machine has: place and text.
    [[nodiscard]] std::vector<std::pair<Vec3, std::string>> announcements() {
        std::vector<std::pair<Vec3, std::string>> found;
        app.world().for_each_unordered<const api::Transform, const gameplay_api::Announcement>(
            [&](api::Entity entity, const api::Transform& transform, const gameplay_api::Announcement& announcement) {
                if (app.world().has<api::RetiredEntity>(entity) || app.world().has<api::RemoveNetEntity>(entity)) {
                    return;
                }
                found.emplace_back(transform.translation, announcement.text);
            });
        return found;
    }

    api::App app;
};

}  // namespace retreat::modules_entry_portals::testing
