// The module preview of the rifle: the arena's numbers and the fox-sized characters its shots are aimed at (the
// scripts are ports of Retreat-Arena's, whose characters are the fox's). Sounds stay off: the preview has no sound
// files.
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_rifle/config.hpp"
#include "retreat_module_rifle/module.hpp"

namespace retreat::preview {

void preview_rifle(engine_api::App& app) {
    // The size of every character: the fox's, so a shot that clearly passes above it misses.
    app.world().insert_resource(gameplay_api::CharacterSize{.radius = 0.35F, .height = 1.2F, .eye_height = 1.0F});
    app.world().insert_resource(modules_rifle::RifleConfig{});
    modules_rifle::install_rifle(app);
}

}  // namespace retreat::preview
