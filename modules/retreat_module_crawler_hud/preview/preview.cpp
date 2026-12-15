// The module preview of crawler_hud: the module with its default looks. Its scripts select it beside `crawler_health`,
// `vitals` and `progression`, whose state the bars show.
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_module_crawler_hud/module.hpp"

namespace retreat::preview {

void preview_crawler_hud(engine_api::App& app) {
    modules_crawler_hud::install_crawler_hud(app);
}

}  // namespace retreat::preview
