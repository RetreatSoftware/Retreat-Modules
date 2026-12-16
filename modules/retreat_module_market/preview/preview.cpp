// The module preview of market: a market spot at the demo character's feet (the shared demo setup gives the character,
// the catalog and the bag through grid_inventory) and `preview.other_listing <price>`, which puts a short sword another
// player ("Bob") sells on the market, so a script can buy it.
#include "retreat_preview/preview.hpp"

#include <cstdint>
#include <string>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_module_market/module.hpp"
#include "retreat_preview/demo_items.hpp"

namespace retreat::preview {

namespace {

engine_api::CommandResult other_listing(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto price = args.parse<std::uint64_t>(0, "price");
    if (!price) {
        return std::unexpected(price.error());
    }
    const modules_market::Listing listing{.item = gameplay_api::GridItem{.uid = {.value = 500000},
                                                                         .base = "short_sword",
                                                                         .rarity = "common",
                                                                         .affixes = {},
                                                                         .level_requirement = 1,
                                                                         .quantity = 1,
                                                                         .size = {1, 3}},
                                          .seller_account = {.value = "bob"},
                                          .seller_character = {.value = "bob-1"},
                                          .seller_name = "Bob",
                                          .price = *price,
                                          .expires_at = 100000};
    const auto written = world.resource<engine_store::RecordStore>().put(
        {.owner = modules_market::market_record_owner(world.resource<gameplay_api::GameWorld>()),
         .part = modules_market::listing_part(listing.item.uid)},
        modules_market::listing_record_version, modules_market::listing_record(listing));
    if (!written) {
        return std::unexpected(args.failure(written.error().message));
    }
    return engine_api::CommandOutcome::proceed();
}

}  // namespace

void preview_market(engine_api::App& app) {
    modules_market::install_market(app);
    demo_items::add_demo_character(app);
    engine_api::World& world = app.world();
    world.resource<gameplay_api::ServiceSpots>().spots.push_back(gameplay_api::ServiceSpot{
        .kind = std::string(modules_market::market_spot_kind), .position = gameplay_api::Vec3{}, .radius = 3.0F});
    engine_api::register_command(app, "preview.other_listing", "preview.other_listing <price>", &other_listing);
}

}  // namespace retreat::preview
