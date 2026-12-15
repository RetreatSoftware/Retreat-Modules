// The module preview of the inventory: the rifle's reserve ammunition and the health kit, the arena's loadout. Install
// it after `projectile_launcher` (one slot per item of the game, so nothing is ever turned away for lack of room). Its
// items go first in the catalog, so the order on screen is the arena's whatever else the run selects. Sounds stay off.
#include "retreat_preview/preview.hpp"

#include <algorithm>

#include "retreat_engine_api/app.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_module_inventory/config.hpp"
#include "retreat_module_inventory/module.hpp"

namespace retreat::preview {

void preview_inventory(engine_api::App& app) {
    auto& catalog = app.world().init_resource<gameplay_api::ItemCatalog>();
    catalog.items.insert(
        catalog.items.begin(),
        {gameplay_api::ItemDefinition{.id = {.value = "rifle_ammo"},
                                      .name = "Rifle rounds",
                                      .kind = gameplay_api::ItemKind::ammo(gameplay_api::WeaponKind::Rifle),
                                      .max_count = 120},
         gameplay_api::ItemDefinition{.id = {.value = "health_kit"},
                                      .name = "Health kit",
                                      .kind = gameplay_api::ItemKind::heal(50),
                                      .max_count = 3}});
    modules_inventory::InventoryConfig config;
    config.slots = static_cast<std::uint32_t>(catalog.items.size());
    config.loadout = {{{.value = "rifle_ammo"}, 60}, {{.value = "health_kit"}, 1}};
    app.world().insert_resource(config);
    modules_inventory::install_inventory(app);
}

}  // namespace retreat::preview
