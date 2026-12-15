// The module preview of equipment: the module with the test level commands on. A script needs a playing character and
// a bag (grid_inventory); the shared demo setup gives the character (`items_demo.play`).
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_module_equipment/module.hpp"
#include "retreat_preview/demo_items.hpp"

namespace retreat::preview {

void preview_equipment(engine_api::App& app) {
    app.insert_resource(modules_equipment::EquipmentConfig{.test_commands = true});
    modules_equipment::install_equipment(app);
    demo_items::add_demo_character(app);
}

}  // namespace retreat::preview
