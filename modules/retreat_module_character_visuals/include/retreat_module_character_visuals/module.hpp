// Character visuals: how player characters look. RENDER ONLY: derived on every machine from shared state, changing
// nothing in the simulation. The rules are in docs/modules/character_visuals.md.
#pragma once

#include "retreat_engine_api/app.hpp"

namespace retreat::modules_character_visuals {

/// Adds the looks. Insert a `CharacterVisualsConfig` first to choose a model. Throws `FatalError` on an invalid one.
void install_character_visuals(engine_api::App& app);

}  // namespace retreat::modules_character_visuals
