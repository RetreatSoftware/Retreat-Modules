// The module preview of grid_inventory: the module with its default numbers. A script needs a playing character; the
// shared demo setup gives one.
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_module_grid_inventory/module.hpp"
#include "retreat_preview/demo_items.hpp"

namespace retreat::preview {

void preview_grid_inventory(engine_api::App& app) {
    modules_grid_inventory::install_grid_inventory(app);
    demo_items::add_demo_character(app);
}

}  // namespace retreat::preview
