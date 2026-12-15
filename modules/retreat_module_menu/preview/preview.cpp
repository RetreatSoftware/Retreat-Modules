// The module in the preview app (retreat_preview/include/retreat_preview/preview.hpp).
#include "retreat_preview/preview.hpp"

#include "retreat_module_menu/module.hpp"

namespace retreat::preview {

void preview_menu(engine_api::App& app) {
    modules_menu::install_menu(app);
}

}  // namespace retreat::preview
