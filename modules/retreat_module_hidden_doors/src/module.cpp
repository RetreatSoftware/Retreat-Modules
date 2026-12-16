#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <span>
#include <string>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/schedule.hpp"

namespace retreat::modules_hidden_doors {

namespace api = engine_api;

const HiddenDoor* HiddenDoorsConfig::door(std::string_view piece) const {
    const auto found = std::ranges::find_if(doors, [&](const HiddenDoor& door) { return door.piece == piece; });
    return found == doors.end() ? nullptr : &*found;
}

std::vector<std::string> HiddenDoorsConfig::problems() const {
    std::vector<std::string> problems;
    if (!(std::isfinite(cancel_move_metres) && cancel_move_metres >= 0.0F)) {
        problems.push_back("cancel_move_metres must be 0 or more, got " + api::display_number(cancel_move_metres));
    }
    const std::array<const std::optional<gameplay_api::SoundCue>*, 1> cues{&open_sound};
    if (const auto valid = gameplay_api::validate_cues(cues); !valid) {
        problems.push_back("open_sound: " + valid.error().message);
    }
    if (model && model->find_first_not_of(" \t\r\n\v\f") == std::string::npos) {
        problems.emplace_back("model must be a path or None, got an empty text");
    }
    for (std::size_t index = 0; index < doors.size(); ++index) {
        const HiddenDoor& door = doors[index];
        const std::string at = std::format("doors[{}] (`{}`)", index, door.piece);
        if (door.piece.find_first_not_of(" \t\r\n\v\f") == std::string::npos) {
            problems.push_back(at + ": piece must name a map piece");
        }
        const bool listed_before = std::ranges::any_of(
            std::span(doors).first(index), [&](const HiddenDoor& other) { return other.piece == door.piece; });
        if (listed_before) {
            problems.push_back(at + ": piece is listed twice");
        }
        if (!(std::isfinite(door.reach) && door.reach > 0.0F)) {
            problems.push_back(at + ": reach must be more than 0, got " + api::display_number(door.reach));
        }
        const std::array<std::pair<const char*, float>, 3> non_negative{{{"channel_seconds", door.channel_seconds},
                                                                         {"roll_distance", door.roll_distance},
                                                                         {"roll_seconds", door.roll_seconds}}};
        for (const auto& [field, value] : non_negative) {
            if (!(std::isfinite(value) && value >= 0.0F)) {
                problems.push_back(
                    std::format("{}: {} must be 0 or more, got {}", at, field, api::display_number(value)));
            }
        }
        const Vec3 direction = door.roll_direction;
        const bool finite = std::isfinite(direction.x) && std::isfinite(direction.y) && std::isfinite(direction.z);
        if (!(finite && std::abs(direction.y) < 1.0e-3F &&
              std::abs(coresdk_math::length(direction) - 1.0F) < 1.0e-3F)) {
            problems.push_back(std::format(
                "{}: roll_direction must be a horizontal unit vector (y 0, length 1), got [{}, {}, {}]", at,
                api::display_number(direction.x), api::display_number(direction.y), api::display_number(direction.z)));
        }
    }
    return problems;
}

void install_hidden_doors(api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    api::World& world = app.world();
    const HiddenDoorsConfig config = world.init_resource<HiddenDoorsConfig>();
    const auto problems = config.problems();
    if (!problems.empty()) {
        std::string joined;
        for (const auto& problem : problems) {
            joined += (joined.empty() ? "" : "\n") + problem;
        }
        throw api::FatalError("invalid HiddenDoorsConfig:\n" + joined);
    }
    api::register_net_state<HiddenDoorState>(world);
    world.init_resource<ChannelEvents>();
    world.init_resource<ReportedPieces>();
    world.init_resource<DrawnDoors>();
    world.init_resource<HeardDoors>();
    api::register_command(app, "door.use", "door.use", &use_command);
    api::allow_client_command(app, "door.use");
    api::register_action(app, {.id = "door_use", .command_line = "door.use", .default_keys = {api::InputKey::F}});
    api::register_command(app, "door.open_now", "door.open_now <door>", &open_now_command);
    api::register_command(app, "door.close_now", "door.close_now <door>", &close_now_command);
    api::register_command(app, "assert.door", "assert.door <door> <open|closed>", &assert_door_command);
    api::register_command(app, "assert.door_rolled", "assert.door_rolled <door> <fraction>", &assert_rolled_command);
    if (config.test_commands) {
        api::allow_client_command(app, "door.open_now");
        api::allow_client_command(app, "door.close_now");
    }
    const std::string rewards(gameplay_api::gameplay_rewards_set);
    const std::string drops(gameplay_api::gameplay_drops_set);
    const auto fixed = api::Schedule::FixedUpdate;
    app.add_system(fixed, api::system_desc("hidden_doors.read_events", &read_events, {}, {}, {rewards}));
    app.add_system(fixed, api::system_desc("hidden_doors.run_channels", &run_channels, {"hidden_doors.read_events"}, {},
                                           {rewards}));
    app.add_system(fixed, api::system_desc("hidden_doors.spawn_doors", &spawn_doors, {}, {}, {drops}));
    app.add_system(fixed, api::system_desc("hidden_doors.close_reset_doors", &close_reset_doors,
                                           {"hidden_doors.spawn_doors"}, {}, {drops}));
    app.add_system(fixed, api::system_desc("hidden_doors.advance_rolls", &advance_rolls,
                                           {"hidden_doors.close_reset_doors"}, {}, {drops}));
    app.add_system(fixed, api::system_desc("hidden_doors.sync_piece_tangibility", &sync_piece_tangibility,
                                           {"hidden_doors.advance_rolls"}, {}, {drops}));
    app.add_system(fixed, api::system_desc("hidden_doors.play_open_sounds", &play_open_sounds, {drops}));
    app.add_system(api::Schedule::Update, api::system_desc("hidden_doors.dress_doors", &dress_doors));
}

}  // namespace retreat::modules_hidden_doors
