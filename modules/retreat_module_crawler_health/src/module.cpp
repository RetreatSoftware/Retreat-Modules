#include "retreat_module_crawler_health/module.hpp"

#include <array>
#include <cmath>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "systems.hpp"

namespace retreat::modules_crawler_health {

std::expected<void, gameplay_api::GameplayError> CrawlerHealthConfig::validate() const {
    if (base_max_health == 0) {
        return std::unexpected(gameplay_api::invalid_data("base_max_health must be at least 1"));
    }
    if (!(std::isfinite(recovery_per_second) && recovery_per_second >= 0.0F)) {
        return std::unexpected(gameplay_api::invalid_data("recovery_per_second must be 0 or more"));
    }
    if (!(std::isfinite(hit_stun_seconds) && hit_stun_seconds >= 0.0F)) {
        return std::unexpected(gameplay_api::invalid_data(std::format(
            "hit_stun_seconds must be 0 or more seconds, got {}", engine_api::display_number(hit_stun_seconds))));
    }
    const std::array<std::pair<std::string_view, const std::optional<gameplay_api::SoundCue>*>, 3> cues{
        {{"hit_sound", &hit_sound}, {"block_sound", &block_sound}, {"death_sound", &death_sound}}};
    for (const auto& [field, cue] : cues) {
        if (!cue->has_value()) {
            continue;
        }
        if (const auto valid = (*cue)->validate(); !valid) {
            return std::unexpected(gameplay_api::invalid_data(std::format("{}: {}", field, valid.error().message)));
        }
    }
    return {};
}

void install_crawler_health(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    engine_api::World& world = app.world();
    if (const auto valid = world.init_resource<CrawlerHealthConfig>().validate(); !valid) {
        throw engine_api::FatalError("invalid CrawlerHealthConfig: " + valid.error().message);
    }
    const CrawlerHealthConfig config = world.resource<CrawlerHealthConfig>();
    engine_api::register_net_state<HealthRecovery>(world);
    engine_api::register_net_state<CombatSoundCounts>(world);
    engine_api::register_command(app, "crawler_health.hurt", "crawler_health.hurt <entity> <amount>", &hurt_command);
    engine_api::register_command(app, "crawler_health.test_heal", "crawler_health.test_heal", &test_heal_command);
    engine_api::register_command(app, "assert.crawler_health", "assert.crawler_health <entity> <points>",
                                 &assert_health_command);
    engine_api::register_command(app, "assert.crawler_health_below", "assert.crawler_health_below <entity> <points>",
                                 &assert_health_below_command);
    engine_api::register_command(app, "assert.crawler_dead", "assert.crawler_dead <entity>", &assert_dead_command);
    engine_api::register_command(app, "assert.hit_stun", "assert.hit_stun <entity> <on|off>",
                                 &assert_hit_stun_command);
    engine_api::register_panel(
        app, {.id = std::string(test_panel),
              .title = "Health (test)",
              .anchor = engine_api::PanelAnchor::TopLeft,
              .direction = engine_api::PanelDirection::Column,
              .entries = {{.id = "heal", .label = "Full heal (test)", .command_line = "crawler_health.test_heal"}},
              .visible = false});
    engine_api::register_hud_widget(app, {.id = std::string(health_widget),
                                          .anchor = engine_api::HudAnchor::TopRight,
                                          .kind = engine_api::HudKind::text(20.0F),
                                          .visible = false});
    // In this order within the damage set (each after the one before it).
    const std::array<std::pair<const char*, engine_api::SystemFn>, 7> damage{{
        {"crawler_health.attach_player_health", &attach_player_health},
        {"crawler_health.attach_sound_counts", &attach_sound_counts},
        {"crawler_health.follow_max_health", &follow_max_health},
        {"crawler_health.count_down_hit_stun", &count_down_hit_stun},
        {"crawler_health.apply_hits", &apply_hits},
        {"crawler_health.recover", &recover},
        {"crawler_health.play_combat_sounds", &play_combat_sounds},
    }};
    const char* previous = nullptr;
    for (const auto& [id, run] : damage) {
        std::vector<std::string> afters;
        if (previous != nullptr) {
            afters.emplace_back(previous);
        }
        app.add_system(engine_api::Schedule::FixedUpdate,
                       engine_api::system_desc(id, run, std::move(afters), {},
                                               {std::string(gameplay_api::gameplay_damage_set)}));
        previous = id;
    }
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("crawler_health.revive_requested", &revive_requested, {}, {},
                                           {std::string(gameplay_api::gameplay_respawned_set)}));
    app.add_system(engine_api::Schedule::Update, engine_api::system_desc("crawler_health.show_readout", &show_readout));
    app.add_system(engine_api::Schedule::Update,
                   engine_api::system_desc("crawler_health.show_test_panel", &show_test_panel));
    if (config.test_commands) {
        engine_api::allow_client_command(app, "crawler_health.test_heal");
    }
}

}  // namespace retreat::modules_crawler_health
