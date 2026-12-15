// Pools, maximums, regeneration and the readout (port of lib.rs).
#include "systems.hpp"

#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <utility>

#include "retreat_combat_kit/readout.hpp"
#include "retreat_combat_kit/who.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/readouts.hpp"
#include "retreat_gameplay_api/stats.hpp"
#include "retreat_module_vitals/config.hpp"
#include "retreat_module_vitals/module.hpp"
#include "retreat_module_vitals/regen.hpp"

namespace retreat::modules_vitals {

namespace {

using gameplay_api::Vitals;

[[nodiscard]] std::pair<std::uint32_t, std::uint32_t> maximums(const gameplay_api::CharacterStats* stats,
                                                               const VitalsConfig& config) {
    if (stats == nullptr) {
        return {config.base_stamina, config.base_mana};
    }
    return {stats->max_stamina, stats->max_mana};
}

[[nodiscard]] bool is_retired(engine_api::World& world, engine_api::Entity entity) {
    return world.has<engine_api::RetiredEntity>(entity);
}

}  // namespace

// A playing character with a player id and no pools yet gets full ones.
void attach_vitals(engine_api::World& world) {
    const VitalsConfig config = world.resource<VitalsConfig>();
    world.for_each_named_in_name_order<const gameplay_api::PlayingCharacter, const gameplay_api::PlayerId>(
        [&](engine_api::Entity body, const gameplay_api::PlayingCharacter&, const gameplay_api::PlayerId&) {
            if (world.has<Vitals>(body) || is_retired(world, body) || world.has<engine_api::RemovePhysicsBody>(body)) {
                return;
            }
            const auto [stamina, mana] = maximums(world.try_get<const gameplay_api::CharacterStats>(body), config);
            world.add<Vitals>(body, Vitals::full(stamina, mana));
        });
}

// A stronger character does not start empty: the pools keep their distance to the top (Vitals::set_maximums).
void follow_maximums(engine_api::World& world) {
    const VitalsConfig config = world.resource<VitalsConfig>();
    world.for_each_named_in_name_order<Vitals>([&](engine_api::Entity body, Vitals& vitals) {
        if (is_retired(world, body)) {
            return;
        }
        const auto [stamina, mana] = maximums(world.try_get<const gameplay_api::CharacterStats>(body), config);
        if (vitals.stamina_max != stamina || vitals.mana_max != mana) {
            vitals.set_maximums(stamina, mana);
        }
    });
}

void regenerate_all(engine_api::World& world) {
    const VitalsConfig config = world.resource<VitalsConfig>();
    const engine_api::DurationNs tick = world.resource<engine_api::FixedTime>().timestep_ns();
    const std::uint32_t stamina = milli_per_tick(config.stamina_per_second, tick);
    const std::uint32_t mana = milli_per_tick(config.mana_per_second, tick);
    world.for_each_named_in_name_order<Vitals>([&](engine_api::Entity body, Vitals& vitals) {
        const auto* health = world.try_get<const gameplay_api::Health>(body);
        if (is_retired(world, body) || (health != nullptr && !health->is_alive())) {
            return;
        }
        Vitals next = vitals;
        regenerate(next, stamina, mana);
        if (!(next == vitals)) {
            vitals = next;
        }
    });
}

void show_readout(engine_api::World& world) {
    std::optional<combat_kit::ReadoutLine> line;
    const auto player = gameplay_api::local_player_id(world.resource<engine_api::NetLocalClient>(),
                                                      world.resource<gameplay_api::SoloPlayer>());
    const auto body = player ? gameplay_api::playing_body(world, *player) : std::nullopt;
    const Vitals* vitals = body ? world.try_get<const Vitals>(body->entity) : nullptr;
    if (vitals != nullptr) {
        line = combat_kit::ReadoutLine{.text = std::format("Stamina {} / {}   Mana {} / {}", vitals->stamina(),
                                                           vitals->stamina_max, vitals->mana(), vitals->mana_max),
                                       .color = engine_api::SrgbColor(0.6F, 0.85F, 1.0F)};
    }
    // A HUD module that draws the pools itself covers this line (contract ReadoutsCovered).
    if (gameplay_api::readout_covered(world, gameplay_api::ReadoutFact::Vitals)) {
        line.reset();
    }
    combat_kit::set_readout(world.resource<engine_api::UiHud>(), vitals_widget, line);
}

}  // namespace retreat::modules_vitals
