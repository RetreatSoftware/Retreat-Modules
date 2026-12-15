// A minimal app that runs fixed ticks one at a time (port of the helpers in tests/crawler_health/main.rs).
#pragma once

#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_module_crawler_health/module.hpp"

namespace retreat::modules_crawler_health::testing {

using engine_api::Entity;
using gameplay_api::Vec3;

[[nodiscard]] inline gameplay_api::Area area(const std::string& id, float x, bool safe, bool home) {
    return gameplay_api::Area{.id = {.value = id},
                              .name = id,
                              .rules = {.safe = safe, .pvp = !safe, .tier = 1, .max_entry_level = std::nullopt},
                              .min = {x - 50.0F, -50.0F},
                              .max = {x + 50.0F, 50.0F},
                              .home = home};
}

// Messages live one tick, so deaths are copied here as they are written.
struct Deaths {
    std::vector<std::pair<Entity, std::optional<Entity>>> list;
};

inline void record_deaths(engine_api::World& world) {
    for (const auto& death : gameplay_api::read_messages<gameplay_api::CombatantDied>(world)) {
        world.resource<Deaths>().list.emplace_back(death.victim, death.killer);
    }
}

class CrawlerApp {
public:
    explicit CrawlerApp(const CrawlerHealthConfig& config = {}, std::uint32_t local_player = 0) {
        app.insert_resource(config);
        install_crawler_health(app);
        app.insert_resource(gameplay_api::MapAreas{.areas = {area("city", 0.0F, true, true),
                                                             area("dungeon", 500.0F, false, false)}});
        app.insert_resource(gameplay_api::SoloPlayer{.player = gameplay_api::PlayerId{.value = local_player}});
        app.world().init_resource<Deaths>();
        app.add_system(engine_api::Schedule::FixedUpdate,
                       engine_api::system_desc("test.record_deaths", &record_deaths,
                                               {std::string(gameplay_api::gameplay_respawned_set)}));
        EXPECT_TRUE(app.finish().has_value());
    }

    [[nodiscard]] Entity player(const std::string& name, float x, std::uint32_t id = 0) {
        const Entity body = app.world().spawn_named(name).value_or(Entity{});
        app.world().add<gameplay_api::PlayerId>(body, gameplay_api::PlayerId{.value = id});
        app.world().add<gameplay_api::PlayingCharacter>(
            body, gameplay_api::PlayingCharacter{
                      .id = {.value = name + "-1"}, .name = name, .account = {.value = name}});
        app.world().add<engine_api::Transform>(body, engine_api::Transform{.translation = {x, 1.0F, 0.0F}});
        app.world().add<gameplay_api::LookAngles>(body);
        return body;
    }

    [[nodiscard]] Entity monster(const std::string& name, float x) {
        const Entity body = app.world().spawn_named(name).value_or(Entity{});
        app.world().add<gameplay_api::Health>(body, gameplay_api::Health::full(40));
        app.world().add<gameplay_api::CombatFaction>(body, gameplay_api::CombatFaction::monster());
        app.world().add<engine_api::Transform>(body, engine_api::Transform{.translation = {x, 1.0F, 0.0F}});
        return body;
    }

    void tick() {
        app.run_fixed_tick();
    }

    [[nodiscard]] std::string error_of(const std::string& line) {
        const auto result = engine_api::run_command_line(app.world(), line);
        return result ? std::string{} : result.error().message;
    }

    void ok(const std::string& line) {
        EXPECT_EQ(error_of(line), "") << line;
    }

    // Writes a hit and runs the tick that judges it.
    void hit(Entity target, std::optional<Entity> attacker, std::uint32_t amount, Vec3 from) {
        gameplay_api::write_message(app.world(), gameplay_api::HitRequested{.target = target,
                                                                            .attacker = attacker,
                                                                            .amount = amount,
                                                                            .kind = gameplay_api::HitKind::Melee,
                                                                            .from = from});
        tick();
    }

    [[nodiscard]] std::uint32_t health(Entity entity) {
        return app.world().get<gameplay_api::Health>(entity).current();
    }

    engine_api::App app;
};

}  // namespace retreat::modules_crawler_health::testing
