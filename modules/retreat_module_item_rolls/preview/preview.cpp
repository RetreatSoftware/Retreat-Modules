// The module preview of item_rolls: the module with test commands on, so a script can grant items and gold.
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_module_item_rolls/module.hpp"

namespace retreat::preview {

void preview_item_rolls(engine_api::App& app) {
    app.insert_resource(modules_item_rolls::ItemRollsConfig{.test_commands = true});
    modules_item_rolls::install_item_rolls(app);
}

}  // namespace retreat::preview
