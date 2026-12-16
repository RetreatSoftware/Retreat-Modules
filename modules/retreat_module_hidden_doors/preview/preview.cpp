// The module preview of hidden_doors: a wall piece `secret_wall` across the view, 2.5 m in front of the spawn point,
// that opens by a one second channel and rolls east.
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_module_hidden_doors/module.hpp"

namespace retreat::preview {

namespace api = engine_api;

void preview_hidden_doors(engine_api::App& app) {
    modules_hidden_doors::HiddenDoorsConfig config;
    config.doors = {{.piece = "secret_wall",
                     .reach = 3.0F,
                     .channel_seconds = 1.0F,
                     .roll_direction = {1.0F, 0.0F, 0.0F},
                     .roll_distance = 3.5F,
                     .roll_seconds = 1.0F}};
    app.insert_resource(config);
    modules_hidden_doors::install_hidden_doors(app);
    api::World& world = app.world();
    // In front of the wall, within its reach.
    world.resource<gameplay_api::SpawnPoints>().points = {{.feet = {0.0F, 0.0F, 2.5F}, .yaw = 0.0F}};
    // The piece as a game's arena map makes it: a fixed box with a look of its own.
    const auto piece = world.spawn_named(modules_hidden_doors::piece_entity_name("secret_wall"));
    if (piece) {
        world.add<api::PhysicsBody>(*piece, api::PhysicsBody{.kind = api::PhysicsBodyKind::Fixed,
                                                             .shape = api::PhysicsShape::cuboid({1.5F, 1.25F, 0.3F})});
        world.add<api::Transform>(*piece, api::Transform{.translation = {0.0F, 1.25F, 0.0F}});
        world.add<api::BoxVisual>(*piece, api::BoxVisual{.size = {3.0F, 2.5F, 0.6F}, .color = {0.55F, 0.55F, 0.62F}});
    }
}

}  // namespace retreat::preview
