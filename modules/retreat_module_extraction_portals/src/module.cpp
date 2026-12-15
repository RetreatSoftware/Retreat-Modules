#include "retreat_module_extraction_portals/module.hpp"

#include <array>
#include <cmath>
#include <format>
#include <string>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/schedule.hpp"

namespace retreat::modules_extraction_portals {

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
    const std::string_view drops = gameplay_api::gameplay_drops_set;
    add_in_set(app, "extraction_portals.attach_extractions", &attach_extractions, drops);
    add_in_set(app, "extraction_portals.age_portals", &age_portals, drops, "extraction_portals.attach_extractions");
    add_in_set(app, "extraction_portals.open_by_chance", &open_by_chance, drops, "extraction_portals.age_portals");
    add_in_set(app, "extraction_portals.open_at_bosses", &open_at_bosses, drops, "extraction_portals.open_by_chance");
    add_in_set(app, "extraction_portals.close_in_reset_dungeons", &close_in_reset_dungeons, drops,
               "extraction_portals.open_at_bosses");
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("extraction_portals.play_extraction_sounds", &play_extraction_sounds,
                                    {std::string(gameplay_api::gameplay_respawned_set)}));
    const std::string_view rewards = gameplay_api::gameplay_rewards_set;
    add_in_set(app, "extraction_portals.read_events", &read_events, rewards);
    add_in_set(app, "extraction_portals.run_channels", &run_channels, rewards, "extraction_portals.read_events");
    app.add_system(api::Schedule::Update, api::system_desc("extraction_portals.dress_portals", &dress_portals));
    app.add_system(api::Schedule::Update, api::system_desc("extraction_portals.show_panel", &show_panel));
}

void add_commands(api::App& app) {
    api::register_command(app, "extraction.use", "extraction.use", &use_command);
    api::allow_client_command(app, "extraction.use");
    api::register_action(
        app, {.id = "extraction_use", .command_line = "extraction.use", .default_keys = {api::InputKey::F}});
    api::register_panel(
        app,
        {.id = std::string(extraction_panel),
         .title = "Extraction",
         .anchor = api::PanelAnchor::TopLeft,
         .direction = api::PanelDirection::Column,
         .entries = {{.id = "extract", .label = "Extract [{key:extraction_use}]", .command_line = "extraction.use"}},
         .visible = false});
    api::register_command(app, "extraction.open_now", "extraction.open_now <spot>", &open_now_command);
    api::register_command(app, "extraction.open_only", "extraction.open_only <spot>", &open_only_command);
    api::register_command(app, "assert.extraction_portals", "assert.extraction_portals <count>",
                          &assert_portals_command);
}

[[nodiscard]] std::expected<void, gameplay_api::GameplayError> more_than_zero(std::string_view field, float value) {
    if (!(std::isfinite(value) && value > 0.0F)) {
        return std::unexpected(gameplay_api::invalid_data(
            std::format("{} must be more than 0, got {}", field, api::display_number(value))));
    }
    return {};
}

}  // namespace

std::expected<void, gameplay_api::GameplayError> ExtractionPortalsConfig::validate() const {
    const auto positive =
        std::to_array<std::pair<std::string_view, float>>({{"check_seconds", check_seconds},
                                                           {"lifetime_seconds", lifetime_seconds},
                                                           {"reach", reach},
                                                           {"cancel_move_metres", cancel_move_metres},
                                                           {"boss_portal_seconds", boss_portal_seconds}});
    for (const auto& [name, value] : positive) {
        if (const auto valid = more_than_zero(name, value); !valid) {
            return valid;
        }
    }
    if (!(std::isfinite(channel_seconds) && channel_seconds >= 0.0F)) {
        return std::unexpected(gameplay_api::invalid_data(
            std::format("channel_seconds must be 0 or more, got {}", api::display_number(channel_seconds))));
    }
    if (open_chance_percent > 100) {
        return std::unexpected(gameplay_api::invalid_data("open_chance_percent goes from 0 to 100"));
    }
    const std::array<const std::optional<gameplay_api::SoundCue>*, 1> cues{&extraction_sound};
    if (const auto valid = gameplay_api::validate_cues(cues); !valid) {
        return std::unexpected(gameplay_api::invalid_data("extraction_sound: " + valid.error().message));
    }
    return {};
}

void install_extraction_portals(api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    api::World& world = app.world();
    if (const auto valid = world.init_resource<ExtractionPortalsConfig>().validate(); !valid) {
        throw api::FatalError("invalid ExtractionPortalsConfig: " + valid.error().message);
    }
    api::register_net_state<ExtractionPortal>(world);
    api::register_net_state<Extractions>(world);
    world.init_resource<PortalClock>();
    world.init_resource<ChannelEvents>();
    add_commands(app);
    add_systems(app);
}

}  // namespace retreat::modules_extraction_portals
