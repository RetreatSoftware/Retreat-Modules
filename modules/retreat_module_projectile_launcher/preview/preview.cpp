// The module preview of the rocket launcher: the arena's numbers, and the launcher and its rockets as catalog items
// (a game with an inventory carries them; a game without one has them from the start). Install it BEFORE `inventory`
// so the inventory has a slot for each item. Sounds stay off: the preview has no sound files.
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_module_projectile_launcher/config.hpp"
#include "retreat_module_projectile_launcher/module.hpp"

namespace retreat::preview {

void preview_projectile_launcher(engine_api::App& app) {
    auto& catalog = app.world().init_resource<gameplay_api::ItemCatalog>();
    catalog.items.push_back({.id = {.value = "rockets"},
                             .name = "Rockets",
                             .kind = gameplay_api::ItemKind::ammo(gameplay_api::WeaponKind::Launcher),
                             .max_count = 8});
    catalog.items.push_back({.id = {.value = "launcher"},
                             .name = "Rocket launcher",
                             .kind = gameplay_api::ItemKind::weapon_of(gameplay_api::WeaponKind::Launcher),
                             .max_count = 1});
    app.world().insert_resource(modules_projectile_launcher::LauncherConfig{});
    modules_projectile_launcher::install_projectile_launcher(app);
}

}  // namespace retreat::preview
