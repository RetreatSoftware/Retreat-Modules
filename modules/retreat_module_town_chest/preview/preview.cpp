// The module preview of town_chest: the chest (the demo setup puts a chest spot at the character's feet). A script
// needs a playing character and a bag (grid_inventory); the shared demo setup gives the character (`items_demo.play`).
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_module_town_chest/module.hpp"
#include "retreat_preview/demo_items.hpp"

namespace retreat::preview {

void preview_town_chest(engine_api::App& app) {
    modules_town_chest::install_town_chest(app);
    demo_items::add_demo_character(app);
}

}  // namespace retreat::preview
