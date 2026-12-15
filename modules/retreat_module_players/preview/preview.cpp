// The module in the preview app (retreat_preview/include/retreat_preview/preview.hpp).
#include "retreat_preview/preview.hpp"

#include "retreat_module_players/module.hpp"

namespace retreat::preview {

void preview_players(engine_api::App& app) {
    modules_players::install_players(app);
}

}  // namespace retreat::preview
