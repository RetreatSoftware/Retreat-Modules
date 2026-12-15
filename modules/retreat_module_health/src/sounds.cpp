// Death and respawn, heard from where they happen (port of `sounds.rs`). Derived from synced state, so a client hears
// the others too; the ids come from the player's life number.
#include <format>
#include <optional>

#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/damage.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/sound.hpp"
#include "retreat_module_health/components.hpp"
#include "retreat_module_health/config.hpp"
#include "systems.hpp"

namespace retreat::modules_health {

// Starts a new life for everyone who respawned in this tick.
void count_lives(engine_api::World& world) {
    for (const auto& message : gameplay_api::read_messages<gameplay_api::PlayerRespawned>(world)) {
        world.for_each_named_in_name_order<const gameplay_api::PlayerId, Life>(
            [&](engine_api::Entity entity, const gameplay_api::PlayerId& player, Life& life) {
                if (player == message.player && !world.has<engine_api::RetiredEntity>(entity)) {
                    ++life.count;
                }
            });
    }
}

// Runs every tick; a sound whose id was heard is not repeated. Death lasts as long as the respawn delay and a new
// life's protection is short, both far below the engine's memory of ids.
void play_life_sounds(engine_api::World& world) {
    const HealthConfig config = world.resource<HealthConfig>();
    const auto client = world.resource<engine_api::NetLocalClient>();
    world.for_each_named_in_name_order<const gameplay_api::PlayerId, const gameplay_api::Health, const Life,
                                       const engine_api::Transform>(
        [&](engine_api::Entity entity, const gameplay_api::PlayerId& player, const gameplay_api::Health& health,
            const Life& life, const engine_api::Transform& transform) {
            const bool dead = !health.is_alive();
            const bool back = !dead && life.count > 0 && world.has<SpawnProtection>(entity);
            const std::optional<gameplay_api::SoundCue>& cue = dead ? config.death_sound : config.respawn_sound;
            if (world.has<engine_api::RetiredEntity>(entity) || !(dead || back) || !cue) {
                return;
            }
            world.resource<engine_api::SoundEvents>().play(
                cue->event(std::format("{}/{}/{}", dead ? "death" : "respawn", player.value, life.count),
                           transform.translation, gameplay_api::event_time(client, player)));
        });
}

}  // namespace retreat::modules_health
