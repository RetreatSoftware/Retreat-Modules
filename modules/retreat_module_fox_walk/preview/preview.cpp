// The module in the preview app (retreat_preview/include/retreat_preview/preview.hpp).
#include "retreat_preview/preview.hpp"

#include "retreat_module_fox_walk/module.hpp"

namespace retreat::preview {

void preview_fox_walk(engine_api::App& app) {
    modules_fox_walk::install_fox_walk(app);
}

}  // namespace retreat::preview
