// The module preview of health: the module with its default numbers. Scripts use its dummy players.
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_module_health/module.hpp"

namespace retreat::preview {

void preview_health(engine_api::App& app) {
    modules_health::install_health(app);
}

}  // namespace retreat::preview
