// The module preview of minimap: the module with its default looks. Scripts spawn the character with `player_spawn`
// and read the map of its area (the testbed map has areas).
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_module_minimap/module.hpp"

namespace retreat::preview {

void preview_minimap(engine_api::App& app) {
    modules_minimap::install_minimap(app);
}

}  // namespace retreat::preview
