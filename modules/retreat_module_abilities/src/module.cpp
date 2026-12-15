#include "retreat_module_abilities/module.hpp"

#include <string>

#include "internal.hpp"
#include "retreat_combat_kit/flight.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_engine_api/visual_effects.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/schedule.hpp"

namespace retreat::modules_abilities {

namespace {

void fly_abilities(engine_api::World& world) {
    combat_kit::fly_projectiles(world, gameplay_api::ProjectileSource::Ability,
                                engine_api::SrgbColor(0.6F, 0.7F, 1.0F));
}

}  // namespace

void install_abilities(engine_api::App& app) {
    namespace api = engine_api;
    gameplay_api::add_gameplay_contract(app);
    api::World& world = app.world();
    world.init_resource<AbilitiesConfig>();
    world.init_resource<api::VisualEffects>();
    api::register_net_state<PendingCast>(world);
    api::register_command(app, "abilities.cast", "abilities.cast <ability> <yaw> <pitch> [view_tick]", &cast_command);
    api::allow_client_command(app, "abilities.cast");
    api::register_command(app, "abilities.slot", "abilities.slot <1-4>", &slot_command);
    api::register_command(app, "assert.ability_casts", "assert.ability_casts <entity> <count>", &assert_casts_command);
    api::register_command(app, "assert.buff", "assert.buff <entity> <stat> <amount>", &assert_buff_command);
    api::register_hud_widget(app, {.id = abilities_widget,
                                   .anchor = api::HudAnchor::TopRight,
                                   .kind = api::HudKind::text(18.0F),
                                   .visible = false});
    const std::string act(gameplay_api::gameplay_act_set);
    const std::string rewards(gameplay_api::gameplay_rewards_set);
    app.add_system(api::Schedule::FixedUpdate, api::system_desc("abilities.cancel_casts_of_the_hurt",
                                                                &cancel_casts_of_the_hurt, {}, {}, {rewards}));
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("abilities.attach_state", &attach_state, {}, {}, {act}));
    app.add_system(api::Schedule::FixedUpdate, api::system_desc("abilities.advance_timers", &advance_timers,
                                                                {"abilities.attach_state"}, {}, {act}));
    app.add_system(api::Schedule::FixedUpdate, api::system_desc("abilities.cast_pending_effects", &cast_pending_effects,
                                                                {"abilities.advance_timers"}, {}, {act}));
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("abilities.fly", &fly_abilities, {"abilities.cast_pending_effects"}, {}, {act}));
    app.add_system(api::Schedule::Update, api::system_desc("abilities.dress_bolts", &dress_bolts));
    app.add_system(api::Schedule::Update, api::system_desc("abilities.show_readout", &show_readout));
    // One call per key: the manifest check reads the action ids as string literals at the call.
    static_assert(ability_slots == 4, "add or remove an ability_<n> action when the number of ability keys changes");
    api::register_action(
        app, {.id = "ability_1", .command_line = "abilities.slot 1", .default_keys = {api::InputKey::Digit1}});
    api::register_action(
        app, {.id = "ability_2", .command_line = "abilities.slot 2", .default_keys = {api::InputKey::Digit2}});
    api::register_action(
        app, {.id = "ability_3", .command_line = "abilities.slot 3", .default_keys = {api::InputKey::Digit3}});
    api::register_action(
        app, {.id = "ability_4", .command_line = "abilities.slot 4", .default_keys = {api::InputKey::Digit4}});
}

}  // namespace retreat::modules_abilities
