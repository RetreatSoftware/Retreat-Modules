#include "retreat_module_sfx/module.hpp"

#include <cstdint>
#include <expected>
#include <string>
#include <utility>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/sound.hpp"

namespace retreat::modules_sfx {

namespace {

// How many effects `sfx.play` has started; names continue from it.
struct EffectCount {
    std::uint32_t value = 0;
};

[[nodiscard]] std::expected<std::string, engine_api::CommandError> path_argument(const engine_api::CommandArgs& args) {
    if (const auto expected = args.expect_count(1); !expected) {
        return std::unexpected(expected.error());
    }
    return args.parse<std::string>(0, "path");
}

engine_api::CommandResult play_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    const auto path = path_argument(args);
    if (!path) {
        return std::unexpected(path.error());
    }
    engine_api::SoundPlayback sound = engine_api::SoundPlayback::effect(*path);
    if (const auto valid = sound.validate(); !valid) {
        return std::unexpected(args.failure(valid.error().message));
    }
    // The first `sfx_<n>` whose name nobody uses yet.
    std::uint32_t& count = world.resource<EffectCount>().value;
    while (true) {
        if (const auto entity = world.spawn_named("sfx_" + std::to_string(++count))) {
            world.add<engine_api::SoundPlayback>(*entity, std::move(sound));
            return engine_api::CommandOutcome::proceed();
        }
    }
}

engine_api::CommandResult music_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    const auto path = path_argument(args);
    if (!path) {
        return std::unexpected(path.error());
    }
    if (const auto old = world.find_by_name(music_entity_name); old && world.has<engine_api::SoundPlayback>(*old)) {
        world.despawn(*old);
    }
    if (*path == "off") {
        return engine_api::CommandOutcome::proceed();
    }
    engine_api::SoundPlayback sound = engine_api::SoundPlayback::music(*path);
    if (const auto valid = sound.validate(); !valid) {
        return std::unexpected(args.failure(valid.error().message));
    }
    const auto entity = world.spawn_named(music_entity_name);
    if (!entity) {
        return std::unexpected(args.failure("another entity is already named `sfx_music`; rename it"));
    }
    world.add<engine_api::SoundPlayback>(*entity, std::move(sound));
    return engine_api::CommandOutcome::proceed();
}

}  // namespace

void install_sfx(engine_api::App& app) {
    app.world().init_resource<EffectCount>();
    engine_api::register_command(app, "sfx.play", "sfx.play <path>", &play_command);
    engine_api::register_command(app, "sfx.music", "sfx.music <path>|off", &music_command);
    engine_api::register_action(
        app, {.id = "sfx_beep", .command_line = "sfx.play sounds/beep.wav", .default_keys = {engine_api::InputKey::P}});
}

}  // namespace retreat::modules_sfx
