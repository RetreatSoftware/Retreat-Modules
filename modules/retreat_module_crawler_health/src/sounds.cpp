// Hits, blocks and deaths, heard from where they happen (port of sounds.rs; the rules are in sound_counts.hpp).
#include <algorithm>
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <string>

#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/sound.hpp"
#include "retreat_module_crawler_health/config.hpp"
#include "retreat_module_crawler_health/sound_counts.hpp"
#include "systems.hpp"

namespace retreat::modules_crawler_health {

namespace {

// The highest counts this machine has heard of each entity, as Rust's `Local` map did. Keyed by the entity's handle
// and name together: a slot reused by another entity counts as a new one (its first sight is silent). Kept while the
// entity lives, seen or not, so what happens to it after a while unseen is still heard.
struct HeardEntry {
    std::string name;
    CombatSoundCounts counts;
};

// NOLINTNEXTLINE(bugprone-exception-escape): the implicit move of std::map may allocate
struct HeardCounts {
    std::map<std::uint32_t, HeardEntry> by_entity;
};

// When this machine plays a sound of an entity: a player's as event_time says; anything else (a monster) is drawn in
// the server's past on a client.
[[nodiscard]] engine_api::EffectTime time_of(const engine_api::NetLocalClient& client,
                                             const gameplay_api::PlayerId* player) {
    if (player != nullptr) {
        return gameplay_api::event_time(client, *player);
    }
    return client.client_id.has_value() ? engine_api::EffectTime::RemoteView : engine_api::EffectTime::Present;
}

}  // namespace

// Where the game is decided (NetInputQueue::accepting is false there): every entity that can be hit gets its counts at
// 0 before its first hit, so the first hit is a rise every machine hears. Clients take the counts from the server.
void attach_sound_counts(engine_api::World& world) {
    if (world.resource<engine_api::NetInputQueue>().accepting) {
        return;
    }
    world.for_each_named_in_name_order<const gameplay_api::Health, const gameplay_api::CombatFaction>(
        [&](engine_api::Entity entity, const gameplay_api::Health&, const gameplay_api::CombatFaction&) {
            if (!world.has<CombatSoundCounts>(entity) && !world.has<engine_api::RetiredEntity>(entity)) {
                world.add<CombatSoundCounts>(entity);
            }
        });
}

// Plays every count that passed the highest this machine saw. The first sight of an entity is silent (it may be old);
// a rewound count is not heard again.
void play_combat_sounds(engine_api::World& world) {
    const CrawlerHealthConfig config = world.resource<CrawlerHealthConfig>();
    const auto client = world.resource<engine_api::NetLocalClient>();
    const auto local = gameplay_api::local_player_id(client, world.resource<gameplay_api::SoloPlayer>());
    auto& heard = world.init_resource<HeardCounts>().by_entity;
    // A dead entity's handle can be reused later (12 version bits), so its memory goes with it.
    std::erase_if(heard, [&](const auto& entry) { return !world.is_alive(engine_api::Entity{.bits = entry.first}); });
    world.for_each_named_in_name_order<const CombatSoundCounts, const engine_api::Transform>(
        [&](engine_api::Entity entity, const CombatSoundCounts& counts, const engine_api::Transform& transform) {
            if (world.has<engine_api::RetiredEntity>(entity)) {
                return;
            }
            const std::string name(world.name_of(entity).value_or(""));
            const auto found = heard.find(entity.bits);
            if (found == heard.end() || found->second.name != name) {
                heard[entity.bits] = HeardEntry{.name = name, .counts = counts};
                return;
            }
            const CombatSoundCounts before = found->second.counts;
            const auto* player = world.try_get<const gameplay_api::PlayerId>(entity);
            const engine_api::EffectTime time = time_of(client, player);
            const auto play = [&](const std::optional<gameplay_api::SoundCue>& cue, const char* what,
                                  std::uint32_t count, std::optional<gameplay_api::Vec3> at) {
                if (cue) {
                    world.resource<engine_api::SoundEvents>().play(
                        cue->event(std::format("{}/{}/{}", what, name, count), at, time));
                }
            };
            const std::optional<gameplay_api::Vec3> here = transform.translation;
            if (counts.hits > before.hits) {
                play(config.hit_sound, "hit", counts.hits, here);
            }
            if (counts.blocks > before.blocks) {
                play(config.block_sound, "block", counts.blocks, here);
            }
            if (counts.deaths > before.deaths) {
                const bool own = player != nullptr && local && *player == *local;
                if (own) {
                    play(config.death_sound, "death", counts.deaths, std::nullopt);
                } else if (counts.last_death_heard_by_all) {
                    play(config.death_sound, "death", counts.deaths, counts.last_death_at);
                }
            }
            const bool victim_here = counts.last_kill_victim && local && local->value == *counts.last_kill_victim;
            if (counts.kills > before.kills && !victim_here) {
                play(config.death_sound, "kill", counts.kills, counts.last_kill_at);
            }
            CombatSoundCounts next = counts;
            next.hits = std::max(counts.hits, before.hits);
            next.blocks = std::max(counts.blocks, before.blocks);
            next.deaths = std::max(counts.deaths, before.deaths);
            next.kills = std::max(counts.kills, before.kills);
            found->second.counts = next;
        });
}

}  // namespace retreat::modules_crawler_health
