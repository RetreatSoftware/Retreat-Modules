#include "retreat_module_combat_hud/module.hpp"

#include <format>
#include <string>

#include "internal.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/schedule.hpp"

namespace retreat::modules_combat_hud {

void install_combat_hud(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    engine_api::World& world = app.world();
    world.init_resource<CombatHudConfig>();
    if (const auto checked = world.resource<CombatHudConfig>().validate(); !checked) {
        throw engine_api::FatalError(std::format("invalid CombatHudConfig: {}", checked.error().message));
    }
    const CombatHudConfig config = world.resource<CombatHudConfig>();
    register_widgets(app, config);
    world.init_resource<HitMarker>();
    world.init_resource<ShownKills>();
    world.init_resource<PickupNotice>();
    world.init_resource<ScoreboardSwitch>();
    engine_api::register_command(app, "hud.scoreboard", "hud.scoreboard <on|off>", &scoreboard_command);
    engine_api::register_command(app, "assert.hud_shown", "assert.hud_shown <widget> <true|false>",
                                 &assert_shown_command);
    engine_api::register_command(app, "assert.hud_text", "assert.hud_text <widget> <words...>", &assert_text_command);
    engine_api::register_action(app, {.id = "hud_scoreboard",
                                      .command_line = std::string(engine_api::held_only),
                                      .default_keys = {engine_api::InputKey::Tab}});
    const auto after_respawned = [&app](std::string id, engine_api::SystemFn run) {
        app.add_system(
            engine_api::Schedule::FixedUpdate,
            engine_api::system_desc(std::move(id), run, {std::string(gameplay_api::gameplay_respawned_set)}));
    };
    after_respawned("combat_hud.hit_marker", &time_hit_marker);
    after_respawned("combat_hud.kill_feed", &time_kill_feed);
    after_respawned("combat_hud.pickup_notice", &time_pickup_notice);
    app.add_system(engine_api::Schedule::Update, engine_api::system_desc("combat_hud.show", &show_hud));
}

}  // namespace retreat::modules_combat_hud
