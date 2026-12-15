#include "retreat_module_entry_portals/module.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <string>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/schedule.hpp"

namespace retreat::modules_entry_portals {

namespace {

namespace api = engine_api;

// Adds a FixedUpdate system to a gameplay set, after `after` when given.
void add_in_set(api::App& app, const char* id, api::SystemFn run, std::string_view set, const char* after = nullptr) {
    std::vector<std::string> afters;
    if (after != nullptr) {
        afters.emplace_back(after);
    }
    app.add_system(api::Schedule::FixedUpdate, api::system_desc(id, run, std::move(afters), {}, {std::string(set)}));
}

void add_systems(api::App& app) {
    const std::string_view act = gameplay_api::gameplay_act_set;
    add_in_set(app, "entry_portals.keep_entrances", &keep_entrances, act);
    add_in_set(app, "entry_portals.protect_until_attack", &protect_until_attack, act, "entry_portals.keep_entrances");
    add_in_set(app, "entry_portals.count_down_way_out", &count_down_way_out, act, "entry_portals.protect_until_attack");
    add_in_set(app, "entry_portals.age_announcements", &age_announcements, act, "entry_portals.count_down_way_out");
    add_in_set(app, "entry_portals.attach_trips", &attach_trips, act, "entry_portals.age_announcements");
    const std::string_view rewards = gameplay_api::gameplay_rewards_set;
    add_in_set(app, "entry_portals.read_events", &read_events, rewards);
    add_in_set(app, "entry_portals.run_channels", &run_channels, rewards, "entry_portals.read_events");
    app.add_system(api::Schedule::FixedUpdate, api::system_desc("entry_portals.play_trip_sounds", &play_trip_sounds,
                                                                {std::string(gameplay_api::gameplay_respawned_set)}));
    app.add_system(api::Schedule::Update, api::system_desc("entry_portals.place_city_portals", &place_city_portals));
    app.add_system(api::Schedule::Update,
                   api::system_desc("entry_portals.dress_entrance_portals", &dress_entrance_portals));
    app.add_system(api::Schedule::Update, api::system_desc("entry_portals.show_panel", &show_panel));
}

void add_commands(api::App& app) {
    api::register_command(app, "portal.enter", "portal.enter", &enter_command);
    api::allow_client_command(app, "portal.enter");
    api::register_command(app, "portal.leave", "portal.leave", &leave_command);
    api::allow_client_command(app, "portal.leave");
    api::register_command(app, "portal.interact", "portal.interact", &interact_command);
    api::allow_client_command(app, "portal.interact");
    api::register_action(
        app, {.id = "portal_interact", .command_line = "portal.interact", .default_keys = {api::InputKey::F}});
    api::register_command(app, "assert.way_out", "assert.way_out <entity> <yes|no>", &assert_way_out);
    api::register_command(app, "assert.protected", "assert.protected <entity>", &assert_protected);
    api::register_command(app, "assert.unprotected", "assert.unprotected <entity>", &assert_unprotected);
    api::register_command(app, "assert.entrance_portals", "assert.entrance_portals <count>", &assert_entrance_portals);
    api::register_command(app, "assert.portal_notice", "assert.portal_notice <text...>", &assert_notice);
}

void add_ui(api::App& app) {
    api::register_panel(app, {.id = std::string(exit_panel),
                              .title = "Entrance",
                              .anchor = api::PanelAnchor::TopLeft,
                              .direction = api::PanelDirection::Column,
                              .entries = {{.id = "leave",
                                           .label = "Leave the dungeon [{key:portal_interact}]",
                                           .command_line = "portal.leave"}},
                              .visible = false});
    api::register_panel(app, {.id = std::string(portal_panel),
                              .title = "Portal",
                              .anchor = api::PanelAnchor::TopLeft,
                              .direction = api::PanelDirection::Column,
                              .entries = {{.id = "enter",
                                           .label = "Enter the portal [{key:portal_interact}]",
                                           .command_line = "portal.enter"}},
                              .visible = false});
    api::register_hud_widget(app, {.id = std::string(notice_widget),
                                   .anchor = api::HudAnchor::TopCenter,
                                   .kind = api::HudKind::text(18.0F),
                                   .visible = false});
}

[[nodiscard]] std::expected<void, gameplay_api::GameplayError> at_least_zero(std::string_view field, float value) {
    if (!(std::isfinite(value) && value >= 0.0F)) {
        return std::unexpected(
            gameplay_api::invalid_data(std::format("{} must be 0 or more, got {}", field, api::display_number(value))));
    }
    return {};
}

}  // namespace

std::expected<void, gameplay_api::GameplayError> EntryPortalsConfig::validate() const {
    const auto numbers =
        std::to_array<std::pair<std::string_view, float>>({{"protection_seconds", protection_seconds},
                                                           {"announcement_seconds", announcement_seconds},
                                                           {"way_out_seconds", way_out_seconds},
                                                           {"enter_seconds", enter_seconds},
                                                           {"leave_seconds", leave_seconds},
                                                           {"cancel_move_metres", cancel_move_metres}});
    for (const auto& [name, value] : numbers) {
        if (const auto valid = at_least_zero(name, value); !valid) {
            return valid;
        }
    }
    const std::array<const std::optional<gameplay_api::SoundCue>*, 1> cues{&portal_sound};
    if (const auto valid = gameplay_api::validate_cues(cues); !valid) {
        return std::unexpected(gameplay_api::invalid_data("portal_sound: " + valid.error().message));
    }
    return {};
}

std::string entrance_entity_name(const gameplay_api::DungeonEntrance& entrance) {
    return "entrance_" + entrance.name;
}

bool may_enter(std::uint32_t level, std::optional<std::uint32_t> max_entry_level) {
    return !max_entry_level || level <= *max_entry_level;
}

// Every machine: protection counts down and ends at once when its character attacks.
void protect_until_attack(api::World& world) {
    std::vector<api::Entity> attackers;
    for (const auto& attack : gameplay_api::read_messages<gameplay_api::AttackStarted>(world)) {
        attackers.push_back(attack.attacker);
    }
    world.for_each_named_in_name_order<gameplay_api::Protection>(
        [&](api::Entity entity, gameplay_api::Protection& protection) {
            if (world.has<api::RetiredEntity>(entity)) {
                return;
            }
            if (std::ranges::find(attackers, entity) != attackers.end() || protection.ticks_left <= 1) {
                world.remove<gameplay_api::Protection>(entity);
            } else {
                --protection.ticks_left;
            }
        });
}

// Every machine: the way out through the entrance closes after its time.
void count_down_way_out(api::World& world) {
    world.for_each_named_in_name_order<WayOut>([&](api::Entity entity, WayOut& way_out) {
        if (world.has<api::RetiredEntity>(entity)) {
            return;
        }
        if (way_out.ticks_left <= 1) {
            world.remove<WayOut>(entity);
        } else {
            --way_out.ticks_left;
        }
    });
}

void install_entry_portals(api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    api::World& world = app.world();
    if (const auto valid = world.init_resource<EntryPortalsConfig>().validate(); !valid) {
        throw api::FatalError("invalid EntryPortalsConfig: " + valid.error().message);
    }
    api::register_net_state<PortalNotice>(world);
    api::register_net_state<WayOut>(world);
    api::register_net_state<PortalTrips>(world);
    world.init_resource<ChannelEvents>();
    world.init_resource<ArrivalCount>();
    world.init_resource<CityPortalSpotsDrawn>();
    add_commands(app);
    add_ui(app);
    add_systems(app);
}

}  // namespace retreat::modules_entry_portals
