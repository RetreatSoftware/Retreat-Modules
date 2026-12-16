// The module preview of world_loot: the demo character and `loot_demo.pile <chest|drop|corpse>`, which puts a pile with
// a sword and a helm at its feet (the game's monsters, chests and deaths make piles).
#include "retreat_preview/preview.hpp"

#include <expected>
#include <string>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_gameplay_api/loot.hpp"
#include "retreat_module_world_loot/module.hpp"
#include "retreat_preview/demo_items.hpp"

namespace retreat::preview {

namespace {

engine_api::CommandResult pile_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto kind = args.parse<std::string>(0, "look");
    if (!kind) {
        return std::unexpected(kind.error());
    }
    auto look = gameplay_api::LootLook::Drop;
    if (*kind == "chest") {
        look = gameplay_api::LootLook::Chest;
    } else if (*kind == "corpse") {
        look = gameplay_api::LootLook::Corpse;
    } else if (*kind != "drop") {
        return std::unexpected(args.failure("`" + *kind + "` is not a pile look (chest, drop or corpse)"));
    }
    std::vector<gameplay_api::GridItem> items{{.uid = {},
                                               .base = "short_sword",
                                               .rarity = "common",
                                               .affixes = {},
                                               .level_requirement = 1,
                                               .quantity = 1,
                                               .size = {1, 3}},
                                              {.uid = {},
                                               .base = "helm",
                                               .rarity = "rare",
                                               .affixes = {},
                                               .level_requirement = 1,
                                               .quantity = 1,
                                               .size = {2, 2}}};
    gameplay_api::spawn_loot_pile(world, *kind, "Demo " + *kind, look, 2.5F, {0.0F, 0.0F, -1.5F}, std::move(items));
    return engine_api::CommandOutcome::proceed();
}

}  // namespace

void preview_world_loot(engine_api::App& app) {
    modules_world_loot::install_world_loot(app);
    demo_items::add_demo_character(app);
    engine_api::register_command(app, "loot_demo.pile", "loot_demo.pile <chest|drop|corpse>", &pile_command);
}

}  // namespace retreat::preview
