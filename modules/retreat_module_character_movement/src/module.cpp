#include "retreat_module_character_movement/module.hpp"

#include <string>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/analog_input.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/physics_contract.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_module_character_movement/config.hpp"

namespace retreat::modules_character_movement {

void install_character_movement(engine_api::App& app) {
    namespace api = engine_api;
    gameplay_api::add_gameplay_contract(app);
    api::add_physics_contract(app);
    api::add_sound_contract(app);
    api::World& world = app.world();
    if (const auto checked = world.init_resource<MovementConfig>().validate(); !checked) {
        throw api::FatalError("invalid MovementConfig: " + checked.error());
    }
    world.init_resource<LocalAim>();
    world.init_resource<MovementSoundsSeen>();
    api::register_net_state<MovementState>(world);
    api::register_command(app, "movement.input",
                          "movement.input <strafe> <advance> <yaw> <pitch> <sprint> <jump> <dash>", &input_command);
    api::allow_client_command(app, "movement.input");
    api::register_command(app, "movement.capture_cursor", "movement.capture_cursor", &capture_cursor_command);
    api::register_command(app, "movement.look", "movement.look <yaw> <pitch>", &look_command);
    api::register_command(app, "assert.movement_grounded", "assert.movement_grounded <player> <true|false>",
                          &assert_grounded_command);
    api::register_command(app, "assert.movement_sprinting", "assert.movement_sprinting <player> <true|false>",
                          &assert_sprinting_command);
    api::register_command(app, "assert.movement_speed",
                          "assert.movement_speed <player> <metres per second> <tolerance>", &assert_speed_command);
    api::register_command(app, "assert.movement_near",
                          "assert.movement_near <player|me> <feet x> <feet y> <feet z> <tolerance>",
                          &assert_near_command);
    api::register_command(app, "assert.movement_look", "assert.movement_look <player> <yaw> <tolerance>",
                          &assert_look_command);
    const std::string held(api::held_only);
    api::register_action(app, {.id = "movement_forward", .command_line = held, .default_keys = {api::InputKey::W}});
    api::register_action(app, {.id = "movement_back", .command_line = held, .default_keys = {api::InputKey::S}});
    api::register_action(app, {.id = "movement_left", .command_line = held, .default_keys = {api::InputKey::A}});
    api::register_action(app, {.id = "movement_right", .command_line = held, .default_keys = {api::InputKey::D}});
    api::register_action(app,
                         {.id = "movement_sprint", .command_line = held, .default_keys = {api::InputKey::ShiftLeft}});
    api::register_action(app, {.id = "movement_jump", .command_line = held, .default_keys = {api::InputKey::Space}});
    api::register_action(app,
                         {.id = "movement_dash", .command_line = held, .default_keys = {api::InputKey::ControlLeft}});
    // Mouse look needs the cursor: a click takes it (only with a character to move), Escape gives it back.
    api::register_action(app, {.id = "movement_capture_cursor",
                               .command_line = "movement.capture_cursor",
                               .default_keys = {api::InputKey::MouseLeft}});
    api::register_action(app, {.id = "movement_release_cursor",
                               .command_line = "input.release_cursor",
                               .default_keys = {api::InputKey::Escape}});
    api::register_axis(app,
                       {.id = strafe_axis, .negative_action = "movement_left", .positive_action = "movement_right"});
    api::register_axis(app,
                       {.id = advance_axis, .negative_action = "movement_back", .positive_action = "movement_forward"});
    // Spawns, deaths and respawns of this tick are decided (the sets also run after the tick's input).
    const auto add = [&app](const char* id, api::SystemFn run, std::string after,
                            std::vector<std::string> in_sets = {}) {
        app.add_system(api::Schedule::FixedUpdate,
                       api::system_desc(id, run, {std::move(after)}, {}, std::move(in_sets)));
    };
    const std::string control(api::physics_control_set);
    add("movement.attach_state", &attach_state, std::string(gameplay_api::gameplay_respawned_set));
    add("movement.send_input", &send_input, "movement.attach_state");
    add("movement.move_characters", &move_characters, "movement.send_input", {control});
    add("movement.teleport_respawned", &teleport_respawned, "movement.move_characters", {control});
    add("movement.sounds", &play_movement_sounds, "movement.teleport_respawned");
}

}  // namespace retreat::modules_character_movement
