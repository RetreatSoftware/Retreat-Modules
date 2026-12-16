#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <utility>

#include "internal.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/schedule.hpp"

namespace retreat::modules_world_loot {

namespace api = engine_api;

void install_world_loot(api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    api::World& world = app.world();
    const WorldLootConfig config = world.init_resource<WorldLootConfig>();
    const std::array<const std::optional<gameplay_api::SoundCue>*, 1> cues{&config.take_sound};
    if (const auto valid = gameplay_api::validate_cues(cues); !valid) {
        throw api::FatalError("invalid WorldLootConfig: take_sound: " + valid.error().message);
    }
    const std::array<std::pair<const char*, float>, 4> numbers{{{"chest_seconds", config.chest_seconds},
                                                                {"drop_seconds", config.drop_seconds},
                                                                {"corpse_seconds", config.corpse_seconds},
                                                                {"cancel_move_metres", config.cancel_move_metres}}};
    for (const auto& [name, value] : numbers) {
        if (!(std::isfinite(value) && value >= 0.0F)) {
            throw api::FatalError("invalid WorldLootConfig: " + std::string(name) + " must be 0 or more, got " +
                                  api::display_number(value));
        }
    }
    world.init_resource<ChannelEvents>();
    world.init_resource<ItemsInWindow>();
    api::register_command(app, "loot.open", "loot.open", &open_command);
    api::register_command(app, "loot.close", "loot.close", &close_command);
    api::register_command(app, "loot.use", "loot.use", &use_command);
    api::register_command(app, "loot.put", "loot.put <uid> <x> <y> <0|1>", &put_command);
    api::allow_client_command(app, "loot.open");
    api::allow_client_command(app, "loot.close");
    api::allow_client_command(app, "loot.put");
    api::register_command(app, "assert.loot_open", "assert.loot_open", &assert_open_command);
    api::register_command(app, "assert.loot_closed", "assert.loot_closed", &assert_closed_command);
    api::register_command(app, "assert.loot_piles", "assert.loot_piles <count>", &assert_piles_command);
    api::register_command(app, "assert.loot_items", "assert.loot_items <pile> <count>", &assert_items_command);
    api::register_action(app, {.id = "loot_use", .command_line = "loot.use", .default_keys = {api::InputKey::F}});
    api::register_panel(app, {.id = std::string(loot_panel),
                              .title = "Loot",
                              .anchor = api::PanelAnchor::TopRight,
                              .direction = api::PanelDirection::Column,
                              .entries = {{.id = "open", .label = "Open [{key:loot_use}]", .command_line = "loot.open"},
                                          {.id = "close", .label = "Close", .command_line = "loot.close"}},
                              .visible = false});
    const auto fixed = api::Schedule::FixedUpdate;
    const std::string rewards(gameplay_api::gameplay_rewards_set);
    app.add_system(fixed, api::system_desc("world_loot.follow_open_piles", &follow_open_piles, {}, {},
                                           {std::string(gameplay_api::gameplay_drops_set)}));
    app.add_system(fixed, api::system_desc("world_loot.play_take_sounds", &play_take_sounds, {}, {},
                                           {std::string(gameplay_api::gameplay_match_set)}));
    app.add_system(fixed, api::system_desc("world_loot.read_events", &read_events, {}, {}, {rewards}));
    app.add_system(
        fixed, api::system_desc("world_loot.run_channels", &run_channels, {"world_loot.read_events"}, {}, {rewards}));
    app.add_system(api::Schedule::Update, api::system_desc("world_loot.dress_piles", &dress_piles));
    app.add_system(api::Schedule::Update, api::system_desc("world_loot.show_panel", &show_panel));
}

}  // namespace retreat::modules_world_loot
