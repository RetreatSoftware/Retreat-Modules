// The module preview of npc_vendor: the vendor with a small stock and prices, a vendor spot at the demo character's
// feet (the shared demo setup gives the character, the catalog and the bag through grid_inventory).
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_module_npc_vendor/module.hpp"
#include "retreat_preview/demo_items.hpp"

namespace retreat::preview {

void preview_npc_vendor(engine_api::App& app) {
    engine_api::World& world = app.world();
    // The demo catalog's bases: a short sword and a helm for sale; gold is the currency.
    auto& config = world.init_resource<modules_npc_vendor::NpcVendorConfig>();
    config.stock = {{.base = "short_sword", .rarity = "common", .level = 1},
                    {.base = "helm", .rarity = "common", .level = 1},
                    {.base = "shield", .rarity = "magic", .level = 1}};
    config.base_values = {{"short_sword", 40}, {"helm", 30}, {"shield", 45}, {"robe", 60}};
    config.rarity_percent = {{"magic", 150}, {"rare", 300}};
    modules_npc_vendor::install_npc_vendor(app);
    demo_items::add_demo_character(app);
    // The demo setup gives the deposit and chest spots; the vendor stands at the same place.
    auto& spots = world.resource<gameplay_api::ServiceSpots>().spots;
    spots.push_back(gameplay_api::ServiceSpot{
        .kind = std::string(modules_npc_vendor::vendor_spot_kind), .position = gameplay_api::Vec3{}, .radius = 3.0F});
}

}  // namespace retreat::preview
