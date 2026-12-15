// The module in the preview app (retreat_preview/include/retreat_preview/preview.hpp).
#include "retreat_preview/preview.hpp"

#include "retreat_module_highscore/module.hpp"

namespace retreat::preview {

void preview_highscore(engine_api::App& app) {
    modules_highscore::install_highscore(app);
}

}  // namespace retreat::preview
