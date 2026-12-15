#include "retreat_module_ranged/module.hpp"

#include <string>

#include "internal.hpp"
#include "retreat_combat_kit/flight.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_engine_api/visual_effects.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/schedule.hpp"

namespace retreat::modules_ranged {

namespace {

void fly_ranged(engine_api::World& world) {
    combat_kit::fly_projectiles(world, gameplay_api::ProjectileSource::Ranged, engine_api::SrgbColor(1.0F, 0.9F, 0.5F));
}

}  // namespace

void install_ranged(engine_api::App& app) {
    namespace api = engine_api;
    gameplay_api::add_gameplay_contract(app);
    api::add_sound_contract(app);
    api::World& world = app.world();
    if (const auto valid = world.init_resource<RangedConfig>().validate(); !valid) {
        throw api::FatalError("invalid RangedConfig: " + valid.error());
    }
    world.init_resource<api::VisualEffects>();
    world.init_resource<RangedInputMemory>();
    world.init_resource<RangedSoundsSeen>();
    api::register_net_state<RangedState>(world);
    api::register_command(app, "ranged.shoot", "ranged.shoot <yaw> <pitch>", &shoot_command);
    api::allow_client_command(app, "ranged.shoot");
    api::register_command(app, "assert.ranged_shots", "assert.ranged_shots <entity> <count>", &assert_shots_command);
    api::register_command(app, "assert.projectiles", "assert.projectiles <count>", &assert_projectiles_command);
    api::register_action(
        app, {.id = "ranged_attack", .command_line = std::string(api::held_only), .default_keys = {api::InputKey::MouseLeft}});
    api::register_hud_widget(app, {.id = ranged_widget,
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
                   api::system_desc("ranged.cancel_shots_of_the_hurt", &cancel_shots_of_the_hurt, {}, {}, {rewards}));
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("ranged.send_input", &send_input, {std::string(api::input_actions_set)}, {act}));
    app.add_system(api::Schedule::FixedUpdate, api::system_desc("ranged.attach_state", &attach_state, {}, {}, {act}));
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("ranged.advance_timers", &advance_timers, {"ranged.attach_state"}, {}, {act}));
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("ranged.release_pending_shots", &release_pending_shots, {"ranged.advance_timers"}, {},
                                    {act}));
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("ranged.fly", &fly_ranged, {"ranged.release_pending_shots"}, {}, {act}));
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("ranged.play_shot_sounds", &play_shot_sounds,
                                    {std::string(gameplay_api::gameplay_respawned_set)}));
    app.add_system(api::Schedule::Update, api::system_desc("ranged.dress_projectiles", &dress_projectiles));
    app.add_system(api::Schedule::Update, api::system_desc("ranged.show_readout", &show_readout));
}

}  // namespace retreat::modules_ranged
