// Preview of retreat_module_character_movement: installs the module with its default numbers (scripts:
// scripts/verify/cpp_module_*.cmds).
#include "retreat_preview/preview.hpp"

#include "retreat_module_character_movement/module.hpp"

namespace retreat::preview {

void preview_character_movement(engine_api::App& app) {
    modules_character_movement::install_character_movement(app);
}

}  // namespace retreat::preview
