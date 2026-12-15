#include "retreat_module_health/module.hpp"

#include <array>
#include <cmath>
#include <format>
#include <string>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "systems.hpp"

namespace retreat::modules_health {

namespace {

// Adds a FixedUpdate system to a gameplay set, after `after` when given.
void add_in_set(engine_api::App& app, const char* id, engine_api::SystemFn run, std::string_view set,
                const char* after = nullptr) {
    std::vector<std::string> afters;
    if (after != nullptr) {
        afters.emplace_back(after);
    }
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc(id, run, std::move(afters), {}, {std::string(set)}));
}

void add_systems(engine_api::App& app) {
    // Timers first, so a timer started in this tick is not counted in it.
    const std::string_view damage = gameplay_api::gameplay_damage_set;
    add_in_set(app, "health.advance_timers", &advance_timers, damage);
    add_in_set(app, "health.attach_health", &attach_health, damage, "health.advance_timers");
    add_in_set(app, "health.end_protection_on_fire", &end_protection_on_fire, damage, "health.attach_health");
    add_in_set(app, "health.apply_heals", &apply_heals, damage, "health.end_protection_on_fire");
    add_in_set(app, "health.request_fall_outs", &request_fall_outs, damage, "health.apply_heals");
    add_in_set(app, "health.apply_kills", &apply_kills, damage, "health.request_fall_outs");
    add_in_set(app, "health.apply_damage", &apply_damage, damage, "health.apply_kills");
    add_in_set(app, "health.respawn_all_on_restart", &respawn_all_on_restart, gameplay_api::gameplay_restart_set);
    add_in_set(app, "health.move_dummies_to_spawn", &move_dummies_to_spawn, gameplay_api::gameplay_respawned_set);
    add_in_set(app, "health.count_lives", &count_lives, gameplay_api::gameplay_respawned_set);
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("health.play_life_sounds", &play_life_sounds,
                                           {std::string(gameplay_api::gameplay_respawned_set)}));
}

[[nodiscard]] std::expected<void, gameplay_api::GameplayError> at_least_zero(std::string_view field, float seconds) {
    if (!std::isfinite(seconds) || seconds < 0.0F) {
        return std::unexpected(gameplay_api::invalid_data(
            std::format("{} must be 0 or more, got {}", field, engine_api::display_number(seconds))));
    }
    return {};
}

}  // namespace

std::expected<void, gameplay_api::GameplayError> HealthConfig::validate() const {
    if (max_health == 0) {
        return std::unexpected(gameplay_api::invalid_data("max_health must be at least 1"));
    }
    if (const auto valid = at_least_zero("respawn_delay_seconds", respawn_delay_seconds); !valid) {
        return valid;
    }
    if (const auto valid = at_least_zero("spawn_protection_seconds", spawn_protection_seconds); !valid) {
        return valid;
    }
    if (!std::isfinite(fall_out_height)) {
        return std::unexpected(gameplay_api::invalid_data("fall_out_height must be a finite number"));
    }
    const std::array<const std::optional<gameplay_api::SoundCue>*, 2> cues{&death_sound, &respawn_sound};
    return gameplay_api::validate_cues(cues);
}

void install_health(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    engine_api::World& world = app.world();
    if (const auto valid = world.init_resource<HealthConfig>().validate(); !valid) {
        throw engine_api::FatalError("invalid HealthConfig: " + valid.error().message);
    }
    gameplay_api::add_message<KillRequested>(app);
    engine_api::register_net_state<SpawnProtection>(world);
    engine_api::register_net_state<Life>(world);
    engine_api::register_net_state<HealthDummy>(world);
    engine_api::register_command(app, "health.add_dummy", "health.add_dummy <player>", &add_dummy_command);
    engine_api::register_command(app, "health.damage", "health.damage <player> <amount> [attacker]", &damage_command);
    engine_api::register_command(app, "health.kill", "health.kill <player>", &kill_command);
    engine_api::register_command(app, "assert.health", "assert.health <player> <hit points>", &assert_health_command);
    engine_api::register_command(app, "assert.health_dead", "assert.health_dead <player>", &assert_dead_command);
    add_systems(app);
}

}  // namespace retreat::modules_health
