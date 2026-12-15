// The module preview of container_ui: the item windows over the demo character. A script grants items (item_rolls),
// the bag and equipment modules own the containers; this module draws them. Select it with
// `# modules: item_rolls,grid_inventory,equipment,container_ui`.
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_module_container_ui/module.hpp"
#include "retreat_preview/demo_items.hpp"

namespace retreat::preview {

void preview_container_ui(engine_api::App& app) {
    modules_container_ui::install_container_ui(app);
    demo_items::add_demo_character(app);
}

}  // namespace retreat::preview
