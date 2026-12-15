#include "retreat_module_inventory/module.hpp"

#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_module_inventory/config.hpp"
#include "retreat_module_inventory/state.hpp"

namespace retreat::modules_inventory {

namespace {

void add_in_set(engine_api::App& app, std::string id, engine_api::SystemFn run, std::string_view set,
                std::vector<std::string> after = {}) {
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc(std::move(id), run, std::move(after), {}, {std::string(set)}));
}

}  // namespace

void install_inventory(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    engine_api::World& world = app.world();
    world.init_resource<InventoryConfig>();
    if (const auto checked = world.resource<InventoryConfig>().validate(world.resource<gameplay_api::ItemCatalog>());
        !checked) {
        throw engine_api::FatalError(std::format("invalid InventoryConfig: {}", checked.error().message));
    }
    world.init_resource<UseButton>();
    world.init_resource<HeardUses>();
    engine_api::register_net_state<ItemUses>(world);
    engine_api::register_command(app, "inventory.grant", "inventory.grant <player> <item> <count>", &grant_command);
    engine_api::register_command(app, "inventory.use", "inventory.use <item>", &use_command);
    engine_api::allow_client_command(app, "inventory.use");
    engine_api::register_command(app, "assert.inventory", "assert.inventory <player> <item> <count>", &assert_command);
    engine_api::register_action(app, {.id = "inventory_use",
                                      .command_line = std::string(engine_api::held_only),
                                      .default_keys = {engine_api::InputKey::E}});
    app.add_system(
        engine_api::Schedule::FixedUpdate,
        engine_api::system_desc("inventory.attach", &attach_inventories, {std::string(engine_api::input_actions_set)},
                                {std::string(gameplay_api::gameplay_act_set)}));
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("inventory.send_input", &send_input, {"inventory.attach"},
                                           {std::string(gameplay_api::gameplay_act_set)}));
    add_in_set(app, "inventory.grants", &apply_grants, gameplay_api::gameplay_items_set);
    add_in_set(app, "inventory.lose_on_death", &lose_on_death, gameplay_api::gameplay_items_set, {"inventory.grants"});
    add_in_set(app, "inventory.use_sounds", &play_use_sounds, gameplay_api::gameplay_items_set,
               {"inventory.lose_on_death"});
    add_in_set(app, "inventory.reset_on_restart", &reset_on_restart, gameplay_api::gameplay_restart_set);
    add_in_set(app, "inventory.reset_on_respawn", &reset_on_respawn, gameplay_api::gameplay_respawned_set);
}

}  // namespace retreat::modules_inventory
