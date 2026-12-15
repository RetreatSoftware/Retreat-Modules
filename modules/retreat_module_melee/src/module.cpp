#include "retreat_module_melee/module.hpp"

#include <string>

#include "internal.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/schedule.hpp"

namespace retreat::modules_melee {

void install_melee(engine_api::App& app) {
    namespace api = engine_api;
    gameplay_api::add_gameplay_contract(app);
    api::add_sound_contract(app);
    api::World& world = app.world();
    if (const auto valid = world.init_resource<MeleeConfig>().validate(); !valid) {
        throw api::FatalError("invalid MeleeConfig: " + valid.error());
    }
    world.init_resource<MeleeInputMemory>();
    world.init_resource<MeleeSoundsSeen>();
    api::register_net_state<MeleeState>(world);
    api::register_command(app, "melee.swing", "melee.swing <yaw> <pitch> [view_tick]", &swing_command);
    api::register_command(app, "melee.guard", "melee.guard <0|1>", &guard_command);
    api::allow_client_command(app, "melee.swing");
    api::allow_client_command(app, "melee.guard");
    api::register_command(app, "assert.melee_swings", "assert.melee_swings <entity> <count>", &assert_swings_command);
    api::register_command(app, "assert.melee_landed", "assert.melee_landed <entity> <count>", &assert_landed_command);
    api::register_command(app, "assert.melee_step", "assert.melee_step <entity> <step|none>", &assert_step_command);
    api::register_command(app, "assert.melee_ready", "assert.melee_ready <entity>", &assert_ready_command);
    api::register_command(app, "assert.guard", "assert.guard <entity> <up|down>", &assert_guard_command);
    const std::string held(api::held_only);
    api::register_action(app, {.id = "melee_attack", .command_line = held, .default_keys = {api::InputKey::MouseLeft}});
    api::register_action(app, {.id = "melee_block", .command_line = held, .default_keys = {api::InputKey::MouseRight}});
    api::register_hud_widget(app, {.id = combat_widget,
                                   .anchor = api::HudAnchor::TopRight,
                                   .kind = api::HudKind::text(18.0F),
                                   .visible = false});
    api::register_hud_widget(app, {.id = crosshair_widget,
                                   .anchor = api::HudAnchor::Center,
                                   .kind = api::HudKind::crosshair(18.0F),
                                   .visible = false});
    const std::string act(gameplay_api::gameplay_act_set);
    const std::string rewards(gameplay_api::gameplay_rewards_set);
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("melee.cancel_swings_of_the_hurt", &cancel_swings_of_the_hurt, {}, {}, {rewards}));
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("melee.send_input", &send_input, {std::string(api::input_actions_set)}, {act}));
    app.add_system(api::Schedule::FixedUpdate, api::system_desc("melee.attach_state", &attach_state, {}, {}, {act}));
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("melee.advance_timers", &advance_timers, {"melee.attach_state"}, {}, {act}));
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("melee.drain_guards", &drain_guards, {"melee.advance_timers"}, {}, {act}));
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("melee.land_pending_swings", &land_pending_swings, {"melee.drain_guards"}, {},
                                    {act}));
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("melee.play_swing_sounds", &play_swing_sounds,
                                    {std::string(gameplay_api::gameplay_respawned_set)}));
    app.add_system(api::Schedule::Update, api::system_desc("melee.show_readout", &show_readout));
}

}  // namespace retreat::modules_melee
