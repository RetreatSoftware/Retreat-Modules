// Attaching hit points, judging hits and reviving (port of rules.rs).
#include <algorithm>
#include <cstdint>
#include <optional>

#include "retreat_combat_kit/who.hpp"
#include "retreat_engine_api/intangible.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/social.hpp"
#include "retreat_gameplay_api/stats.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_crawler_health/config.hpp"
#include "retreat_module_crawler_health/recovery.hpp"
#include "retreat_module_crawler_health/sound_counts.hpp"
#include "systems.hpp"

namespace retreat::modules_crawler_health {

namespace {

using engine_api::Entity;
using gameplay_api::CombatFaction;
using gameplay_api::Health;

[[nodiscard]] bool is_retired(engine_api::World& world, Entity entity) {
    return world.has<engine_api::RetiredEntity>(entity);
}

// Changes the sound counts of `entity` (if it has them and is not retired).
template <class Change>
void count(engine_api::World& world, Entity entity, Change&& change) {
    auto* counts = world.try_get<CombatSoundCounts>(entity);
    if (counts == nullptr || is_retired(world, entity)) {
        return;
    }
    CombatSoundCounts next = *counts;
    change(next);
    if (!(next == *counts)) {
        *counts = next;
    }
}

[[nodiscard]] bool has_counts(engine_api::World& world, Entity entity) {
    return world.has<CombatSoundCounts>(entity) && !is_retired(world, entity);
}

[[nodiscard]] std::optional<gameplay_api::PartyMember> party_of(engine_api::World& world,
                                                                std::optional<Entity> entity) {
    const auto* party = entity ? world.try_get<const gameplay_api::PartyMember>(*entity) : nullptr;
    return party != nullptr && !is_retired(world, *entity) ? std::optional(*party) : std::nullopt;
}

// Everything about one judged hit that its target needs, copied before anything is changed.
struct Judged {
    std::uint32_t amount = 0;
    bool killed = false;
    bool blocked = false;
    std::uint32_t remaining = 0;
};

// Applies the hit to the target's pools and returns what happened; nullopt when it does not land.
[[nodiscard]] std::optional<Judged> judge(engine_api::World& world, const gameplay_api::HitRequested& request,
                                          const CrawlerHealthConfig& config) {
    const Entity target = request.target;
    auto* health = world.try_get<Health>(target);
    const auto* faction = world.try_get<const CombatFaction>(target);
    const auto* transform = world.try_get<const engine_api::Transform>(target);
    if (health == nullptr || faction == nullptr || transform == nullptr || is_retired(world, target)) {
        return std::nullopt;
    }
    // Arrival protection (crawler phase 4): nothing lands on a protected character.
    if (!health->is_alive() || request.attacker == target || world.has<gameplay_api::Protection>(target)) {
        return std::nullopt;
    }
    std::optional<CombatFaction> attacker_faction;
    if (request.attacker && !is_retired(world, *request.attacker)) {
        if (const auto* found = world.try_get<const CombatFaction>(*request.attacker)) {
            attacker_faction = *found;
        }
    }
    const auto rules = combat_kit::area_rules_at(world, transform->translation);
    // Party members never hurt each other (crawler phase 5).
    const bool together =
        gameplay_api::same_party(party_of(world, request.attacker), party_of(world, request.target));
    if (!gameplay_api::can_harm(attacker_faction, *faction, rules ? &*rules : nullptr, together)) {
        return std::nullopt;
    }
    const auto* guard = world.try_get<const gameplay_api::Guard>(target);
    const auto* look = world.try_get<const gameplay_api::LookAngles>(target);
    auto* vitals = world.try_get<gameplay_api::Vitals>(target);
    const float yaw = look != nullptr ? look->yaw : 0.0F;
    bool blocked = false;
    if (guard != nullptr && gameplay_api::guard_blocks(*guard, transform->translation, yaw, request.from) &&
        vitals != nullptr) {
        gameplay_api::Vitals next = *vitals;
        if (next.try_spend_stamina(guard->stamina_per_block * gameplay_api::milli, 0)) {
            *vitals = next;
            blocked = true;
        }
    }
    const std::uint32_t amount = blocked ? 0 : request.amount;
    Health next = *health;
    const gameplay_api::DamageOutcome outcome = next.apply_damage(amount);
    if (!(next == *health)) {
        *health = next;
    }
    if (auto* recovery = world.try_get<HealthRecovery>(target); recovery != nullptr && outcome.applied > 0) {
        HealthRecovery pool = *recovery;
        pool.after_damage(outcome.applied, config.recovery_percent);
        if (!(pool == *recovery)) {
            *recovery = pool;
        }
    }
    return Judged{.amount = outcome.applied, .killed = outcome.killed, .blocked = blocked, .remaining = next.current()};
}

}  // namespace

// Gives every playing character's body its hit points and side.
void attach_player_health(engine_api::World& world) {
    const CrawlerHealthConfig config = world.resource<CrawlerHealthConfig>();
    world.for_each_named_in_name_order<const gameplay_api::PlayingCharacter, const gameplay_api::PlayerId>(
        [&](Entity body, const gameplay_api::PlayingCharacter&, const gameplay_api::PlayerId&) {
            if (world.has<Health>(body) || is_retired(world, body) || world.has<engine_api::RemovePhysicsBody>(body)) {
                return;
            }
            const auto* stats = world.try_get<const gameplay_api::CharacterStats>(body);
            const std::uint32_t max = stats != nullptr ? stats->max_health : config.base_max_health;
            world.add<Health>(body, Health::full(max));
            world.add<CombatFaction>(body, CombatFaction::player());
            world.add<HealthRecovery>(body);
        });
}

// Keeps players' maximums equal to their stats.
void follow_max_health(engine_api::World& world) {
    world.for_each_named_in_name_order<Health, const gameplay_api::CharacterStats, const CombatFaction>(
        [&](Entity entity, Health& health, const gameplay_api::CharacterStats& stats, const CombatFaction& faction) {
            if (is_retired(world, entity) || faction.kind != CombatFaction::Kind::Player) {
                return;
            }
            if (health.max() != std::max(stats.max_health, 1U)) {
                health.set_max(stats.max_health);
            }
        });
}

// One tick off every hit stun (on every machine, so the stun ends in the same tick everywhere).
void count_down_hit_stun(engine_api::World& world) {
    world.for_each_named_in_name_order<gameplay_api::HitStun>([&](Entity entity, gameplay_api::HitStun& stun) {
        if (!is_retired(world, entity) && stun.active()) {
            --stun.ticks_left;
        }
    });
}

// Judges every hit of this tick (see the module docs).
void apply_hits(engine_api::World& world) {
    const CrawlerHealthConfig config = world.resource<CrawlerHealthConfig>();
    const std::uint32_t stun_ticks =
        gameplay_api::ticks_from_seconds(config.hit_stun_seconds, world.resource<engine_api::FixedTime>().timestep_ns());
    for (const gameplay_api::HitRequested& request : gameplay_api::read_messages<gameplay_api::HitRequested>(world)) {
        const std::optional<Judged> judged = judge(world, request, config);
        if (!judged) {
            continue;
        }
        const Entity target = request.target;
        const CombatFaction faction = world.get<CombatFaction>(target);
        const gameplay_api::Vec3 at = world.get<engine_api::Transform>(target).translation;
        gameplay_api::write_message(world, gameplay_api::HitApplied{.target = target,
                                                                    .attacker = request.attacker,
                                                                    .amount = judged->amount,
                                                                    .kind = request.kind,
                                                                    .blocked = judged->blocked,
                                                                    .remaining = judged->remaining});
        if (judged->blocked) {
            count(world, target, [](CombatSoundCounts& counts) { ++counts.blocks; });
        } else if (judged->killed) {
            // The dead leave the place this tick, so a death is heard from its killer; a player also counts its own
            // (sound_counts.hpp).
            std::optional<Entity> killer = request.attacker;
            if (killer && !has_counts(world, *killer)) {
                killer.reset();
            }
            std::optional<std::uint32_t> victim_player;
            if (const auto* player = world.try_get<const gameplay_api::PlayerId>(target); player != nullptr) {
                victim_player = player->value;
            }
            if (killer) {
                count(world, *killer, [&](CombatSoundCounts& counts) {
                    ++counts.kills;
                    counts.last_kill_at = at;
                    counts.last_kill_victim = victim_player;
                });
            }
            if (!killer || victim_player) {
                count(world, target, [&](CombatSoundCounts& counts) {
                    ++counts.deaths;
                    counts.last_death_at = at;
                    counts.last_death_heard_by_all = !killer.has_value();
                });
            }
        } else if (judged->amount > 0) {
            count(world, target, [](CombatSoundCounts& counts) { ++counts.hits; });
            if (faction.kind == CombatFaction::Kind::Player && stun_ticks > 0) {
                // The hit reaction: nothing else for the player until it ends (contract HitStun).
                world.add<gameplay_api::HitStun>(target, gameplay_api::HitStun{.ticks_left = stun_ticks});
            }
        }
        if (judged->killed) {
            gameplay_api::write_message(world, gameplay_api::CombatantDied{
                                                   .victim = target, .faction = faction, .killer = request.attacker, .position = at});
            if (faction.kind == CombatFaction::Kind::Player) {
                world.add<engine_api::Intangible>(target);
            }
        }
    }
}

// Brings back to life with full health every body death return asked for (crawler phase 4).
void revive_requested(engine_api::World& world) {
    for (const gameplay_api::ReviveRequested& request : gameplay_api::read_messages<gameplay_api::ReviveRequested>(world)) {
        auto* health = world.try_get<Health>(request.target);
        if (health == nullptr || is_retired(world, request.target)) {
            continue;
        }
        const Health full = Health::full(health->max());
        if (!(full == *health)) {
            *health = full;
        }
        if (auto* recovery = world.try_get<HealthRecovery>(request.target); recovery != nullptr) {
            *recovery = HealthRecovery{};
        }
        world.remove<engine_api::Intangible>(request.target);
    }
}

}  // namespace retreat::modules_crawler_health
