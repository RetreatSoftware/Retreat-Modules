// The module preview of vitals: the module with its default numbers. Scripts spawn the characters with `player_spawn`.
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_module_vitals/module.hpp"

namespace retreat::preview {

void preview_vitals(engine_api::App& app) {
    modules_vitals::install_vitals(app);
}

}  // namespace retreat::preview
