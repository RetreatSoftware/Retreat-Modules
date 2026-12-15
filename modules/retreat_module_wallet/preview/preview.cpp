// The module preview of wallet: the wallet with a deposit spot at the demo character's feet. A script needs a playing
// character and a bag (grid_inventory); the shared demo setup gives the character (`items_demo.play`) and the spot.
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_module_wallet/module.hpp"
#include "retreat_preview/demo_items.hpp"

namespace retreat::preview {

void preview_wallet(engine_api::App& app) {
    modules_wallet::install_wallet(app);
    demo_items::add_demo_character(app);
}

}  // namespace retreat::preview
