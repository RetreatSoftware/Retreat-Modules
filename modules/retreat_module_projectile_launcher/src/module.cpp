#include "retreat_module_projectile_launcher/module.hpp"

#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/visual_effects.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_module_projectile_launcher/config.hpp"
#include "retreat_module_projectile_launcher/state.hpp"

namespace retreat::modules_projectile_launcher {

namespace {

void add_in_set(engine_api::App& app, std::string id, engine_api::SystemFn run, std::string_view set,
                std::vector<std::string> after = {}) {
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc(std::move(id), run, std::move(after), {}, {std::string(set)}));
}

}  // namespace

void install_projectile_launcher(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    engine_api::World& world = app.world();
    world.init_resource<LauncherConfig>();
    if (const auto checked = world.resource<LauncherConfig>().validate(); !checked) {
        throw engine_api::FatalError(std::format("invalid LauncherConfig: {}", checked.error().message));
    }
    engine_api::add_visual_effect_contract(app);
    world.init_resource<LauncherTrigger>();
    engine_api::register_net_state<LauncherState>(world);
    engine_api::register_net_state<Rocket>(world);
    engine_api::register_command(app, "launcher.fire", "launcher.fire <yaw> <pitch>", &fire_command);
    engine_api::register_command(app, "launcher.reload", "launcher.reload", &reload_command);
    engine_api::allow_client_command(app, "launcher.fire");
    engine_api::allow_client_command(app, "launcher.reload");
    engine_api::register_command(app, "assert.launcher_ammo", "assert.launcher_ammo <player> <rockets>",
                                 &assert_ammo_command);
    engine_api::register_command(app, "assert.launcher_hits", "assert.launcher_hits <player> <hits>",
                                 &assert_hits_command);
    engine_api::register_command(app, "assert.launcher_rockets", "assert.launcher_rockets <flying>",
                                 &assert_rockets_command);
    engine_api::register_action(app, {.id = "launcher_fire",
                                      .command_line = std::string(engine_api::held_only),
                                      .default_keys = {engine_api::InputKey::MouseRight}});
    engine_api::register_action(app, {.id = "launcher_reload",
                                      .command_line = std::string(engine_api::held_only),
                                      .default_keys = {engine_api::InputKey::R}});
    // Before the timers, so a shot without a network is in this tick's rules.
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("projectile_launcher.send_input", &send_input,
                                           {std::string(engine_api::input_actions_set)},
                                           {std::string(gameplay_api::gameplay_act_set)}));
    add_in_set(app, "projectile_launcher.attach", &attach_launchers, gameplay_api::gameplay_act_set);
    add_in_set(app, "projectile_launcher.timers", &advance_timers, gameplay_api::gameplay_act_set,
               {"projectile_launcher.attach"});
    add_in_set(app, "projectile_launcher.fly", &fly_rockets, gameplay_api::gameplay_act_set,
               {"projectile_launcher.timers"});
    add_in_set(app, "projectile_launcher.count_hits", &count_rocket_hits, gameplay_api::gameplay_match_set);
    add_in_set(app, "projectile_launcher.clear_rockets", &remove_rockets, gameplay_api::gameplay_restart_set);
    add_in_set(app, "projectile_launcher.refill", &refill_respawned, gameplay_api::gameplay_respawned_set);
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("projectile_launcher.own_reload", &play_own_reload,
                                           {std::string(gameplay_api::gameplay_respawned_set)}));
    app.add_system(engine_api::Schedule::Update, engine_api::system_desc("projectile_launcher.dress", &dress_rockets));
}

}  // namespace retreat::modules_projectile_launcher
