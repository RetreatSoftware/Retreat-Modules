#include "retreat_module_player_spawn/module.hpp"

#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_module_player_spawn/config.hpp"

namespace retreat::modules_player_spawn {
namespace {

namespace api = engine_api;

void validate(const PlayerSpawnConfig& config) {
    const auto refuse = [](const std::string& problem) {
        throw api::FatalError("invalid PlayerSpawnConfig: " + problem);
    };
    if (!(std::isfinite(config.autosave_seconds) && config.autosave_seconds > 0.0F)) {
        refuse("autosave_seconds must be more than 0, got " + api::display_number(config.autosave_seconds));
    }
    if (config.max_bodies == 0) {
        refuse("max_bodies must be at least 1");
    }
    if (!(std::isfinite(config.linger_seconds) && config.linger_seconds >= 0.0F)) {
        refuse("linger_seconds must be 0 or more, got " + api::display_number(config.linger_seconds));
    }
}

// A FixedUpdate system in the gameplay `act` set (before health: a new character gets its health in the tick it
// appears), after `after`.
void add_act_system(api::App& app, const char* id, api::SystemFn run, std::vector<std::string> after = {}) {
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc(id, run, std::move(after), {}, {std::string(gameplay_api::gameplay_act_set)}));
}

}  // namespace

void install_player_spawn(api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    api::World& world = app.world();
    const PlayerSpawnConfig config = world.init_resource<PlayerSpawnConfig>();
    validate(config);
    world.init_resource<CharacterEntries>();
    world.init_resource<LingerCount>();
    world.init_resource<AutosaveTicks>();
    api::register_command(app, "spawn.join", "spawn.join <player>", &join_command);
    api::register_command(app, "spawn.solo", "spawn.solo <player>", &solo_command);
    api::register_command(app, "spawn.leave", "spawn.leave <player>", &leave_command);
    api::register_command(app, "assert.lingering", "assert.lingering <body> <yes|no>", &assert_lingering_command);
    api::register_command(app, "spawn.set_linger_seconds", "spawn.set_linger_seconds <seconds>",
                          &set_linger_seconds_command);
    api::register_command(app, "assert.spawn_count", "assert.spawn_count <characters>", &assert_count_command);
    if (config.spawn_on_join) {
        add_act_system(app, "player_spawn.remove_left", &remove_left_clients);
        add_act_system(app, "player_spawn.spawn_joined", &spawn_joined_clients, {"player_spawn.remove_left"});
    } else {
        add_act_system(app, "player_spawn.disconnected", &handle_disconnected_characters);
        add_act_system(app, "player_spawn.left", &remove_left_characters, {"player_spawn.disconnected"});
        add_act_system(app, "player_spawn.entered", &spawn_entered_characters, {"player_spawn.left"});
        add_act_system(app, "player_spawn.linger", &count_down_lingering, {"player_spawn.entered"});
        add_act_system(app, "player_spawn.autosave", &autosave_places, {"player_spawn.linger"});
    }
}

}  // namespace retreat::modules_player_spawn
