// The module preview of crawler_health: one playing character, `player_0`, standing in a home area that covers the
// arena's `graybox` map (load it with `arena.load graybox` for ground and walls). It is the demo scene the other
// crawler previews (vitals, progression, crawler_hud, minimap, death_return) share: their scripts select this module
// first. `preview.place <x> <z>` moves the character. The test commands and panel are on.
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_module_crawler_health/config.hpp"
#include "retreat_module_crawler_health/module.hpp"

namespace retreat::preview {
namespace {

// The character stands at the middle of the map (the feet at 0).
void spawn_character(engine_api::World& world) {
    const gameplay_api::PlayerId player{.value = 0};
    const auto entity = world.spawn_named(gameplay_api::player_entity_name(player));
    if (!entity) {
        return;
    }
    world.add<gameplay_api::PlayerId>(*entity, player);
    world.add<gameplay_api::PlayingCharacter>(
        *entity,
        gameplay_api::PlayingCharacter{.id = {.value = "demo-1"}, .name = "Demo", .account = {.value = "demo"}});
    world.add<engine_api::Transform>(*entity, engine_api::Transform{.translation = {0.0F, 0.9F, 0.0F}});
    world.add<gameplay_api::InArea>(*entity, gameplay_api::InArea{.area = {.value = "demo"}});
    world.add<gameplay_api::LookAngles>(*entity);
}

engine_api::CommandResult place_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto x = args.parse<float>(0, "x");
    const auto z = args.parse<float>(1, "z");
    if (!x || !z) {
        return std::unexpected(!x ? x.error() : z.error());
    }
    const auto entity = world.find_by_name(gameplay_api::player_entity_name({.value = 0}));
    if (!entity) {
        return std::unexpected(args.failure("the preview character does not exist yet"));
    }
    world.get<engine_api::Transform>(*entity).translation = {*x, 0.9F, *z};
    return engine_api::CommandOutcome::proceed();
}

}  // namespace

void preview_crawler_health(engine_api::App& app) {
    modules_crawler_health::CrawlerHealthConfig config;
    config.test_commands = true;
    app.insert_resource(config);
    modules_crawler_health::install_crawler_health(app);
    app.insert_resource(gameplay_api::MapAreas{
        .areas = {gameplay_api::Area{.id = {.value = "demo"},
                                     .name = "Demo",
                                     .rules = {.safe = false, .pvp = true, .tier = 1, .max_entry_level = std::nullopt},
                                     .min = {-35.0F, -35.0F},
                                     .max = {35.0F, 35.0F},
                                     .home = true}}});
    app.insert_resource(gameplay_api::SpawnPoints{.points = {{.feet = {0.0F, 0.0F, 0.0F}, .yaw = 0.0F}}});
    app.insert_resource(gameplay_api::SoloPlayer{.player = gameplay_api::PlayerId{.value = 0}});
    app.add_system(engine_api::Schedule::Startup, engine_api::system_desc("preview.spawn_character", &spawn_character));
    engine_api::register_command(app, "preview.place", "preview.place <x> <z>", &place_command);
}

}  // namespace retreat::preview
