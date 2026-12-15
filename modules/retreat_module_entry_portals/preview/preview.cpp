// The module preview of entry_portals: the module with its default numbers and a demo scene (a city with a portal, a
// dungeon 24 m east with its fixed entrance); the scripts use it with player_spawn.
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_assets/assets.hpp"
#include "retreat_engine_assets/shapes.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_module_entry_portals/module.hpp"

namespace retreat::preview {

namespace {

namespace api = engine_api;

// The demo scene of the portal previews (the same in each, whichever of them a run selects): a city around the origin
// (the sandbox's 8 m slab is its floor) and a dungeon 24 m east with a floor of its own.
void demo_scene(api::World& world) {
    auto& areas = world.resource<gameplay_api::MapAreas>();
    if (areas.areas.empty()) {
        areas.areas = {{.id = {"city"},
                        .name = "City",
                        .rules = {.safe = true, .pvp = false, .tier = 0, .max_entry_level = std::nullopt},
                        .min = {-10.0F, -10.0F},
                        .max = {10.0F, 10.0F},
                        .home = true},
                       {.id = {"dungeon"},
                        .name = "Dungeon",
                        .rules = {.safe = false, .pvp = true, .tier = 1, .max_entry_level = std::nullopt},
                        .min = {12.0F, -10.0F},
                        .max = {36.0F, 10.0F},
                        .home = false}};
    }
    // A spawn point in the city (if no module gave one) and one in the dungeon.
    auto& points = world.resource<gameplay_api::SpawnPoints>().points;
    if (points.empty()) {
        points.push_back({.feet = {0.0F, 0.0F, 3.0F}, .yaw = 0.0F});
    }
    points.push_back({.feet = {22.0F, 0.0F, 0.0F}, .yaw = 0.0F});
    if (!world.find_by_name("demo_dungeon_floor")) {
        const auto floor = world.spawn_named("demo_dungeon_floor");
        if (floor) {
            world.add<api::Transform>(*floor, api::Transform{.translation = {24.0F, 0.0F, 0.0F}});
            world.add<api::PhysicsBody>(*floor,
                                        api::PhysicsBody{.kind = api::PhysicsBodyKind::Fixed,
                                                         .shape = api::PhysicsShape::cuboid({12.0F, 0.5F, 10.0F}),
                                                         .shape_offset = {0.0F, -0.5F, 0.0F}});
            world.add<engine_assets::MeshRenderer>(
                *floor, engine_assets::MeshRenderer{.mesh = engine_assets::plane_mesh(24.0F),
                                                    .material = engine_assets::plain_material(0.35F, 0.30F, 0.30F)});
        }
    }
}

// Every player's body is a playing character here (the account module makes them in a game).
void make_characters(api::World& world) {
    for (const auto entity : world.holders_of<gameplay_api::PlayerId>()) {
        if (world.has<gameplay_api::PlayingCharacter>(entity)) {
            continue;
        }
        const auto id = world.get<gameplay_api::PlayerId>(entity).value;
        world.add<gameplay_api::PlayingCharacter>(
            entity,
            gameplay_api::PlayingCharacter{.id = {"demo-" + std::to_string(id)}, .name = "Demo", .account = {"demo"}});
    }
}

}  // namespace

void preview_entry_portals(engine_api::App& app) {
    modules_entry_portals::install_entry_portals(app);
    demo_scene(app.world());
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("entry_portals.make_characters", &make_characters, {}, {"gameplay.act"}));
    app.world().insert_resource(gameplay_api::EntryPortalSpots{
        .spots = {{.name = "gate", .position = {0.0F, 0.0F, 3.0F}, .radius = 4.5F, .dungeon = {"dungeon"}}}});
    app.world().insert_resource(gameplay_api::DungeonEntrances{
        .entrances = {{.name = "gate", .feet = {22.0F, 0.0F, 0.0F}, .yaw = 0.0F, .radius = 1.5F}}});
}

}  // namespace retreat::preview
