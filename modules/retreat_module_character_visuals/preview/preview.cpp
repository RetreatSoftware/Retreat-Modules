// The module preview of character_visuals: the fox model, plus stand-in players that a script moves.
// There is no movement module in the preview, so `preview.player <id> <x> <z>` spawns a body-less player and
// `preview.move <id> <vx> <vy> <vz> [grounded]` gives it a velocity that a fixed-tick system applies to its position.
#include "retreat_preview/preview.hpp"

#include <charconv>
#include <expected>
#include <numbers>
#include <string>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/character_motion.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_character_visuals/config.hpp"
#include "retreat_module_character_visuals/module.hpp"

namespace retreat::preview {
namespace {

constexpr float fixed_step_seconds = 1.0F / 64.0F;

using engine_api::CommandArgs;
using engine_api::CommandOutcome;
using engine_api::CommandResult;

modules_character_visuals::Clip clip(std::string name, float rate, std::optional<float> matched_speed) {
    return {.name = std::move(name), .rate = rate, .matched_speed = matched_speed};
}

// The arena's fox (Retreat-Arena `character_visuals()`): about 1.2 m tall, faces +Z, no idle or jump clip.
modules_character_visuals::CharacterVisualsConfig fox_config() {
    modules_character_visuals::CharacterVisualsConfig config;
    config.model = modules_character_visuals::CharacterModel{.path = "models/Fox.glb",
                                                             .scale = 0.012F,
                                                             .yaw = std::numbers::pi_v<float>,
                                                             .idle = clip("Survey", 1.0F, std::nullopt),
                                                             .walk = clip("Walk", 1.0F, 3.0F),
                                                             .run = clip("Run", 1.0F, 7.0F),
                                                             .air = clip("Run", 0.4F, std::nullopt)};
    config.flat_colors = true;
    return config;
}

CommandResult player_command(engine_api::World& world, const CommandArgs& args) {
    const auto id = args.parse<std::uint32_t>(0, "player");
    const auto x = args.parse<float>(1, "x");
    const auto z = args.parse<float>(2, "z");
    if (!id || !x || !z) {
        return std::unexpected(!id ? id.error() : (!x ? x.error() : z.error()));
    }
    const gameplay_api::PlayerId player_id{.value = *id};
    const auto entity = world.spawn_named(gameplay_api::player_entity_name(player_id));
    if (!entity) {
        return std::unexpected(args.failure("could not create the player entity"));
    }
    world.add<gameplay_api::PlayerId>(*entity, player_id);
    world.add<engine_api::Transform>(*entity, engine_api::Transform{.translation = {*x, 0.6F, *z}});
    world.add<engine_api::PhysicsVelocity>(*entity, engine_api::PhysicsVelocity{});
    world.add<engine_api::CharacterGround>(*entity,
                                           engine_api::CharacterGround{.grounded = true, .normal = {0.0F, 1.0F, 0.0F}});
    return CommandOutcome::proceed();
}

CommandResult move_command(engine_api::World& world, const CommandArgs& args) {
    const auto id = args.parse<std::uint32_t>(0, "player");
    const auto vx = args.parse<float>(1, "vx");
    const auto vy = args.parse<float>(2, "vy");
    const auto vz = args.parse<float>(3, "vz");
    if (!id || !vx || !vy || !vz) {
        return std::unexpected(!id ? id.error() : (!vx ? vx.error() : (!vy ? vy.error() : vz.error())));
    }
    const auto entity = world.find_by_name(gameplay_api::player_entity_name({.value = *id}));
    if (!entity || !world.has<engine_api::PhysicsVelocity>(*entity)) {
        return std::unexpected(args.failure("there is no preview player " + std::to_string(*id)));
    }
    world.get<engine_api::PhysicsVelocity>(*entity).linear = {*vx, *vy, *vz};
    const bool airborne = args.rest(4).empty() ? false : args.rest(4)[0] == "air";
    world.get<engine_api::CharacterGround>(*entity).grounded = !airborne;
    return CommandOutcome::proceed();
}

void apply_velocities(engine_api::World& world) {
    world.for_each_unordered<const engine_api::PhysicsVelocity, engine_api::Transform>(
        [](engine_api::Entity, const engine_api::PhysicsVelocity& velocity, engine_api::Transform& transform) {
            transform.translation = transform.translation + velocity.linear * fixed_step_seconds;
        });
}

}  // namespace

void preview_character_visuals(engine_api::App& app) {
    app.insert_resource(fox_config());
    modules_character_visuals::install_character_visuals(app);
    engine_api::register_command(app, "preview.player", "preview.player <id> <x> <z>", &player_command);
    engine_api::register_command(app, "preview.move", "preview.move <id> <vx> <vy> <vz> [air]", &move_command);
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("preview.apply_velocities", &apply_velocities));
}

}  // namespace retreat::preview
