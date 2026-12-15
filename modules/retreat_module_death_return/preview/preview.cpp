// The module preview of death_return: the module beside `crawler_health` (its scripts select both: a hit kills, the
// dead are sent home and revived).
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_module_death_return/module.hpp"

namespace retreat::preview {

void preview_death_return(engine_api::App& app) {
    modules_death_return::install_death_return(app);
}

}  // namespace retreat::preview
