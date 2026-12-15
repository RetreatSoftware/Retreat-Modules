// The module in the preview app (retreat_preview/include/retreat_preview/preview.hpp).
#include "retreat_preview/preview.hpp"

#include "retreat_module_match/module.hpp"

namespace retreat::preview {

void preview_match(engine_api::App& app) {
    modules_match::install_match(app);
}

}  // namespace retreat::preview
