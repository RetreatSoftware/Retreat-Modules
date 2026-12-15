// The module's entry point (port of `lib.rs`).
#include "retreat_module_character_visuals/module.hpp"

#include <format>

#include "retreat_engine_api/error.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_module_character_visuals/config.hpp"
#include "systems.hpp"

namespace retreat::modules_character_visuals {

void install_character_visuals(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    app.world().init_resource<CharacterVisualsConfig>();
    if (const auto valid = app.world().resource<CharacterVisualsConfig>().validate(); !valid) {
        throw engine_api::FatalError(std::format("invalid CharacterVisualsConfig: {}", valid.error()));
    }
    register_visual_commands(app);
    // Looks follow the frame's fixed ticks: `Update`, before the engine draws.
    app.add_system(engine_api::Schedule::Update,
                   engine_api::system_desc("character_visuals.animate", &animate_layered_characters));
    app.add_system(
        engine_api::Schedule::Update,
        engine_api::system_desc("character_visuals.dress_players", &dress_players, {"character_visuals.animate"}));
    app.add_system(engine_api::Schedule::Update,
                   engine_api::system_desc("character_visuals.dress_outfits", &dress_outfits,
                                           {"character_visuals.dress_players"}));
    // After the engine has decided this frame's drawn poses (`Update`). `PostUpdate` because a module cannot name the
    // engine's set, which only exists where render smoothing is installed.
    app.add_system(engine_api::Schedule::PostUpdate,
                   engine_api::system_desc("character_visuals.face_remote_players", &face_remote_players));
}

}  // namespace retreat::modules_character_visuals
