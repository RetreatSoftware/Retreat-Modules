#include "retreat_module_loot/module.hpp"

#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_module_loot/config.hpp"
#include "retreat_module_loot/state.hpp"

namespace retreat::modules_loot {

namespace {

void add_in_set(engine_api::App& app, std::string id, engine_api::SystemFn run, std::string_view set,
                std::vector<std::string> after = {}) {
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc(std::move(id), run, std::move(after), {}, {std::string(set)}));
}

}  // namespace

void install_loot(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    engine_api::World& world = app.world();
    world.init_resource<LootConfig>();
    if (const auto checked = world.resource<LootConfig>().validate(world.resource<gameplay_api::ItemCatalog>());
        !checked) {
        throw engine_api::FatalError(std::format("invalid LootConfig: {}", checked.error().message));
    }
    world.init_resource<HeardPickups>();
    world.init_resource<DropCounter>();
    engine_api::register_net_state<Pickup>(world);
    engine_api::register_command(app, "assert.loot_available", "assert.loot_available <spot> <true|false>",
                                 &assert_available_command);
    engine_api::register_command(app, "assert.loot_drops", "assert.loot_drops <count>", &assert_drops_command);
    const std::string_view pickup = gameplay_api::gameplay_pickup_set;
    add_in_set(app, "loot.attach_records", &attach_records, pickup);
    add_in_set(app, "loot.place", &place_spot_pickups, pickup, {"loot.attach_records"});
    add_in_set(app, "loot.timers", &advance_timers, pickup, {"loot.place"});
    add_in_set(app, "loot.take", &take_pickups, pickup, {"loot.timers"});
    add_in_set(app, "loot.sounds", &play_pickup_sounds, pickup, {"loot.take"});
    add_in_set(app, "loot.drop_lost", &drop_lost_items, gameplay_api::gameplay_drops_set);
    add_in_set(app, "loot.reset_on_restart", &reset_on_restart, gameplay_api::gameplay_restart_set);
    app.add_system(engine_api::Schedule::Update, engine_api::system_desc("loot.dress", &dress_pickups));
}

}  // namespace retreat::modules_loot
