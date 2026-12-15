// The module in the preview app (retreat_preview/include/retreat_preview/preview.hpp).
#include "retreat_preview/preview.hpp"

#include "retreat_module_sfx/module.hpp"

namespace retreat::preview {

void preview_sfx(engine_api::App& app) {
    modules_sfx::install_sfx(app);
}

}  // namespace retreat::preview
