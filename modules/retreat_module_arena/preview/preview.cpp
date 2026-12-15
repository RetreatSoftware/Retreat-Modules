// The module in the preview app (retreat_preview/include/retreat_preview/preview.hpp).
#include "retreat_preview/preview.hpp"

#include "retreat_module_arena/module.hpp"

namespace retreat::preview {

void preview_arena(engine_api::App& app) {
    modules_arena::install_arena(app);
}

}  // namespace retreat::preview
