// The module in the preview app (retreat_preview/include/retreat_preview/preview.hpp).
#include "retreat_preview/preview.hpp"

#include "retreat_module_keybindings/module.hpp"

namespace retreat::preview {

void preview_keybindings(engine_api::App& app) {
    modules_keybindings::install_keybindings(app);
}

}  // namespace retreat::preview
