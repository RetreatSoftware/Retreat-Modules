// The module preview of music: the module with no sound files (the testbed has none), so a script proves the mood and
// the loops' commands; the game gives the cues.
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_module_music/module.hpp"

namespace retreat::preview {

void preview_music(engine_api::App& app) {
    modules_music::install_music(app);
}

}  // namespace retreat::preview
