// The module in the preview app (retreat_preview/include/retreat_preview/preview.hpp).
#include "retreat_preview/preview.hpp"

#include "retreat_module_spawner/module.hpp"

namespace retreat::preview {

void preview_spawner(engine_api::App& app) {
    modules_spawner::install_spawner(app);
}

}  // namespace retreat::preview
