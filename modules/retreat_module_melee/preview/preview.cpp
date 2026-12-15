// Preview of retreat_module_melee: the combat stage (a hero, training dummies, the demo weapons) and the module with
// its default numbers (scripts: scripts/verify/cpp_module_melee.cmds).
#include "retreat_preview/preview.hpp"

#include "retreat_combat_kit/preview_setup.hpp"
#include "retreat_module_melee/module.hpp"

namespace retreat::preview {

void preview_melee(engine_api::App& app) {
    combat_kit::preview::install_combat_stage(app);
    modules_melee::install_melee(app);
}

}  // namespace retreat::preview
