// The module preview of dungeon_chests: one chest spot in front of the demo character with a loot table of swords and
// gold (the scripts open it with world_loot).
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_gameplay_api/loot.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_module_dungeon_chests/module.hpp"
#include "retreat_preview/demo_items.hpp"

namespace retreat::preview {

void preview_dungeon_chests(engine_api::App& app) {
    modules_dungeon_chests::DungeonChestsConfig config;
    config.kinds = {{.id = "chest",
                     .title = "Chest",
                     .loot_table = "demo_chest",
                     .item_level = 1,
                     .xp = 10,
                     .refill_seconds = 60.0F}};
    app.insert_resource(config);
    modules_dungeon_chests::install_dungeon_chests(app);
    demo_items::add_demo_character(app);
    engine_api::World& world = app.world();
    auto& tables = world.resource<gameplay_api::LootTables>();
    tables.tables.push_back({.id = "demo_chest", .items = {2, 2}, .gold = {20, 20}, .bases = {"short_sword"}});
    tables.gold_base = "gold";
    world.resource<gameplay_api::ChestSpots>().spots = {
        {.name = "plaza", .kind = "chest", .feet = {0.0F, 0.0F, -1.5F}, .yaw = 0.0F}};
}

}  // namespace retreat::preview
