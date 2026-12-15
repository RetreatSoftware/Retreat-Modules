// The module's systems and commands (not public).
#pragma once

#include "retreat_engine_api/app.hpp"

namespace retreat::modules_character_visuals {

void animate_layered_characters(engine_api::World& world);
void dress_players(engine_api::World& world);
void dress_outfits(engine_api::World& world);
void face_remote_players(engine_api::World& world);
void register_visual_commands(engine_api::App& app);

}  // namespace retreat::modules_character_visuals
