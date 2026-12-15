#include "retreat_module_rifle/module.hpp"

#include <format>
#include <string>

#include "internal.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/visual_effects.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_module_rifle/config.hpp"

namespace retreat::modules_rifle {

namespace {

void add_in_set(engine_api::App& app, std::string id, engine_api::SystemFn run, std::string_view set,
                std::vector<std::string> after = {}) {
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc(std::move(id), run, std::move(after), {}, {std::string(set)}));
}

}  // namespace

void install_rifle(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    engine_api::World& world = app.world();
    world.init_resource<RifleConfig>();
    if (const auto checked = world.resource<RifleConfig>().validate(); !checked) {
        throw engine_api::FatalError(std::format("invalid RifleConfig: {}", checked.error().message));
    }
    engine_api::add_visual_effect_contract(app);
    world.init_resource<RifleTrigger>();
    world.init_resource<RifleSeenShots>();
    engine_api::register_net_state<RifleState>(world);
    engine_api::register_net_state<RifleShot>(world);
    engine_api::register_command(app, "rifle.fire", "rifle.fire <yaw> <pitch> [view_tick]", &fire_command);
    engine_api::register_command(app, "rifle.reload", "rifle.reload", &reload_command);
    engine_api::allow_client_command(app, "rifle.fire");
    engine_api::allow_client_command(app, "rifle.reload");
    engine_api::register_command(app, "assert.rifle_ammo", "assert.rifle_ammo <player> <rounds>", &assert_ammo_command);
    engine_api::register_command(app, "assert.rifle_hits", "assert.rifle_hits <player> <hits>", &assert_hits_command);
    engine_api::register_action(app, {.id = "rifle_fire",
                                      .command_line = std::string(engine_api::held_only),
                                      .default_keys = {engine_api::InputKey::MouseLeft}});
    engine_api::register_action(app, {.id = "rifle_reload",
                                      .command_line = std::string(engine_api::held_only),
                                      .default_keys = {engine_api::InputKey::R}});
    // Before the timers, so a shot without a network is in this tick's rules.
    app.add_system(
        engine_api::Schedule::FixedUpdate,
        engine_api::system_desc("rifle.send_input", &send_input, {std::string(engine_api::input_actions_set)},
                                {std::string(gameplay_api::gameplay_act_set)}));
    add_in_set(app, "rifle.attach", &attach_rifles, gameplay_api::gameplay_act_set);
    add_in_set(app, "rifle.timers", &advance_timers, gameplay_api::gameplay_act_set, {"rifle.attach"});
    add_in_set(app, "rifle.count_hits", &count_rifle_hits, gameplay_api::gameplay_match_set);
    add_in_set(app, "rifle.refill", &refill_respawned, gameplay_api::gameplay_respawned_set);
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("rifle.show_shots", &show_other_shots,
                                           {std::string(gameplay_api::gameplay_respawned_set)}));
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("rifle.own_reload", &play_own_reload,
                                           {std::string(gameplay_api::gameplay_respawned_set)}));
}

}  // namespace retreat::modules_rifle
