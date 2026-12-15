// A monster's life: appearing at its spot, dying (experience and loot) and coming back (Rust `life.rs`).
#include "retreat_module_monsters/life.hpp"

#include <algorithm>
#include <format>

#include "report.hpp"
#include "retreat_combat_kit/who.hpp"
#include "retreat_engine_api/character_motion.hpp"
#include "retreat_engine_api/intangible.hpp"
#include "retreat_engine_api/net_interest.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/gate.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/item_roll.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/loot.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/progression.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_monsters/monster.hpp"
#include "systems.hpp"

namespace retreat::modules_monsters {

namespace {

using engine_api::Entity;
using engine_api::World;

float strength_at(World& world, const Vec3& feet) {
    const gameplay_api::Area* area = world.resource<const gameplay_api::MapAreas>().at(feet);
    const std::uint32_t tier = area != nullptr ? area->rules.tier : 1;
    return tier_strength(world.resource<const MonstersConfig>().strength_per_tier, tier);
}

std::optional<std::string> spawn_monster(World& world, const gameplay_api::MonsterSpot& spot, std::uint32_t life) {
    const MonstersConfig& config = world.resource<const MonstersConfig>();
    const MonsterKind* kind = config.kind(spot.kind);
    if (kind == nullptr) {
        report_problem(
            std::format("spot `{}` names kind `{}`, which MonstersConfig::kinds does not have", spot.name, spot.kind));
        return std::nullopt;
    }
    const gameplay_api::CharacterSize size = kind->body(world.resource<const gameplay_api::CharacterSize>());
    const float strength = strength_at(world, spot.feet);
    std::string name = monster_entity_name(spot.name, life);
    const Vec3 center = size.center(spot.feet);
    const auto spawned = world.spawn_named(name);
    if (!spawned) {
        report_problem(std::format("cannot spawn `{}`: {}", name, spawned.error().message));
        return std::nullopt;
    }
    const Entity entity = *spawned;
    world.add<engine_api::PhysicsBody>(entity,
                                       engine_api::PhysicsBody::character(size.capsule_half_height(), size.radius));
    world.add<engine_api::Transform>(entity, engine_api::Transform{.translation = center});
    world.add<engine_api::CharacterStepping>(
        entity, engine_api::CharacterStepping{.max_step_height = 0.35F, .max_slope_degrees = 45.0F});
    world.add<gameplay_api::LookAngles>(entity, gameplay_api::LookAngles{.yaw = spot.yaw, .pitch = 0.0F});
    world.add<gameplay_api::Health>(entity, gameplay_api::Health::full(scaled(kind->health, strength)));
    world.add<Strength>(entity, Strength{strength});
    world.add<gameplay_api::CombatFaction>(entity, gameplay_api::CombatFaction::monster());
    world.add<engine_api::NetServerDriven>(entity);
    world.add<Monster>(entity, Monster{.kind = kind->id, .spot = spot.name});
    world.add<Brain>(entity, Brain{.home = center});
    return name;
}

void drop_loot(World& world, const MonstersConfig& config, const MonsterKind& kind, const std::string& table_id,
               const std::string& spot, std::uint32_t life, const Vec3& center) {
    const gameplay_api::LootTables& tables = world.resource<const gameplay_api::LootTables>();
    const gameplay_api::LootTable* table = tables.table(table_id);
    if (table == nullptr) {
        report_problem(std::format("kind `{}` names unknown loot table `{}`", kind.id, table_id));
        return;
    }
    const engine_api::SimulationSeed* seed = world.try_resource<engine_api::SimulationSeed>();
    if (seed == nullptr) {
        report_problem(
            std::format("no `SimulationSeed` resource, so `{}` drops nothing; the engine's start-up inserts it, a "
                        "test app inserts it next to `SimulationRng`",
                        spot));
        return;
    }
    engine_api::SimulationRng stream{.rng = seed->stream(drop_stream, drop_stream_key(spot, life))};
    gameplay_api::SimulationDice dice(stream);
    std::vector<gameplay_api::GridItem> items = gameplay_api::roll_loot(
        world.resource<const gameplay_api::GridItemCatalog>(), tables, *table, kind.item_level, dice);
    if (items.empty()) {
        return;
    }
    const Vec3 feet = kind.body(world.resource<const gameplay_api::CharacterSize>()).feet(center);
    const Entity pile = gameplay_api::spawn_loot_pile(
        world, std::format("drop_{}_{}", spot, life), std::format("{}'s loot", kind.name), gameplay_api::LootLook::Drop,
        config.drop_reach, feet + Vec3{0.0F, 0.3F, 0.0F}, std::move(items));
    const engine_api::DurationNs timestep = world.resource<const engine_api::FixedTime>().timestep_ns();
    world.add<DropAge>(pile, DropAge{gameplay_api::ticks_from_seconds(config.drop_seconds, timestep)});
}

}  // namespace

std::string monster_entity_name(const std::string& spot, std::uint32_t life) {
    return std::format("monster_{}_{}", spot, life);
}

std::string drop_stream_key(const std::string& spot, std::uint32_t life) {
    return std::format("{}/{}", spot, life);
}

std::vector<std::pair<std::string, std::uint32_t>> split_xp(std::uint32_t xp,
                                                            const std::map<std::string, std::uint32_t>& dealt) {
    std::uint64_t total = 0;
    for (const auto& [who, damage] : dealt) {
        total += damage;
    }
    if (total == 0 || xp == 0) {
        return {};
    }
    std::vector<std::pair<std::string, std::uint32_t>> shares;
    std::uint32_t given = 0;
    for (const auto& [who, damage] : dealt) {
        if (damage == 0) {
            continue;
        }
        const auto share = static_cast<std::uint32_t>(static_cast<std::uint64_t>(xp) * damage / total);
        shares.emplace_back(who, share);
        given += share;
    }
    // The top dealer; on a tie the first name (the map walks names in order).
    const std::string* top = nullptr;
    std::uint32_t top_damage = 0;
    for (const auto& [who, damage] : dealt) {
        if (top == nullptr || damage > top_damage) {
            top = &who;
            top_damage = damage;
        }
    }
    if (top != nullptr) {
        const auto entry = std::ranges::find_if(shares, [&](const auto& share) { return share.first == *top; });
        if (entry != shares.end()) {
            entry->second += xp - given;
        }
    }
    return shares;
}

void spawn_due(World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    const std::vector<gameplay_api::MonsterSpot> spots = world.resource<const gameplay_api::MonsterSpots>().spots;
    for (const gameplay_api::MonsterSpot& spot : spots) {
        // A dungeon no gate leads to holds no monster (its spot waits, its timer unchanged).
        const gameplay_api::Area* area = world.resource<const gameplay_api::MapAreas>().at(spot.feet);
        if (area != nullptr && world.resource<const gameplay_api::ClosedDungeons>().is_closed(area->id)) {
            continue;
        }
        SpotLife life;
        const auto found = world.resource<const SpotLives>().lives.find(spot.name);
        if (found != world.resource<const SpotLives>().lives.end()) {
            life = found->second;
        }
        if (life.alive.has_value() || life.waits_for_reset) {
            continue;
        }
        if (life.respawn_ticks > 0) {
            life.respawn_ticks -= 1;
        } else if (std::optional<std::string> name = spawn_monster(world, spot, life.lives + 1)) {
            life.lives += 1;
            life.alive = std::move(name);
        } else {
            // Unknown kind: try again in a minute (the report says why).
            life.respawn_ticks = 64 * 60;
        }
        world.resource<SpotLives>().lives[spot.name] = std::move(life);
    }
}

void reward_deaths(World& world) {
    const std::vector<gameplay_api::HitApplied> hits = gameplay_api::read_messages<gameplay_api::HitApplied>(world);
    const std::vector<gameplay_api::CombatantDied> died =
        gameplay_api::read_messages<gameplay_api::CombatantDied>(world);
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    // A hit that took points and did not kill raises the monster's hurt count (its cry).
    for (const gameplay_api::HitApplied& hit : hits) {
        const bool dies = std::ranges::any_of(died, [&](const auto& death) { return death.victim == hit.target; });
        if (hit.amount == 0 || hit.blocked || hit.remaining == 0 || dies) {
            continue;
        }
        if (Monster* monster = world.try_get<Monster>(hit.target)) {
            monster->hurts += 1;
        }
    }
    for (const gameplay_api::HitApplied& hit : hits) {
        if (!hit.attacker.has_value() || hit.amount == 0) {
            continue;
        }
        const Entity attacker = *hit.attacker;
        if (world.try_get<Monster>(hit.target) == nullptr ||
            world.try_get<gameplay_api::PlayerId>(attacker) == nullptr) {
            continue;
        }
        const std::string name = std::string(world.name_of(attacker).value_or(""));
        if (name.empty()) {
            continue;
        }
        DamageTally tally;
        if (const DamageTally* old = world.try_get<DamageTally>(hit.target)) {
            tally = *old;
        }
        tally.dealt[name] += hit.amount;
        world.add<DamageTally>(hit.target, std::move(tally));
    }
    const MonstersConfig config = world.resource<const MonstersConfig>();
    const engine_api::DurationNs timestep = world.resource<const engine_api::FixedTime>().timestep_ns();
    for (const gameplay_api::CombatantDied& death : died) {
        if (death.faction.kind != gameplay_api::CombatFaction::Kind::Monster) {
            continue;
        }
        const Monster* found_monster = world.try_get<Monster>(death.victim);
        if (found_monster == nullptr) {
            continue;
        }
        const Monster monster = *found_monster;
        const MonsterKind* found_kind = config.kind(monster.kind);
        if (found_kind == nullptr) {
            continue;
        }
        const MonsterKind kind = *found_kind;
        DamageTally tally;
        if (const DamageTally* old = world.try_get<DamageTally>(death.victim)) {
            tally = *old;
        }
        const Strength* strength_found = world.try_get<Strength>(death.victim);
        const float strength = strength_found != nullptr ? strength_found->value : 1.0F;
        for (const auto& [who, amount] : split_xp(scaled(kind.xp, strength), tally.dealt)) {
            const std::optional<Entity> body = combat_kit::named(world, who);
            if (body.has_value() && amount > 0) {
                gameplay_api::write_message(
                    world, gameplay_api::XpAwarded{
                               .body = *body, .amount = amount, .source = gameplay_api::XpSource::Monster});
            }
        }
        std::uint32_t life = 0;
        const auto spot_life = world.resource<const SpotLives>().lives.find(monster.spot);
        if (spot_life != world.resource<const SpotLives>().lives.end()) {
            life = spot_life->second.lives;
        }
        if (kind.loot_table.has_value()) {
            drop_loot(world, config, kind, *kind.loot_table, monster.spot, life, death.position);
        }
        // The body stays for its death clip: still, and nothing bumps into it.
        world.add<Dying>(death.victim, Dying{gameplay_api::ticks_from_seconds(kind.death_seconds, timestep)});
        world.add<engine_api::Intangible>(death.victim);
        world.add<engine_api::PhysicsVelocitySet>(death.victim, engine_api::PhysicsVelocitySet{Vec3{}});
        world.remove<Brain>(death.victim);
        if (kind.boss) {
            const Vec3 feet = kind.body(world.resource<const gameplay_api::CharacterSize>()).feet(death.position);
            const gameplay_api::Area* area = world.resource<const gameplay_api::MapAreas>().at(feet);
            if (area != nullptr) {
                gameplay_api::write_message(world, gameplay_api::BossDefeated{.area = area->id, .feet = feet});
            } else {
                report_problem(
                    std::format("boss `{}` died outside every area; its dungeon cannot be cleared", monster.spot));
            }
        }
        auto& lives = world.resource<SpotLives>().lives;
        if (const auto spot = lives.find(monster.spot); spot != lives.end()) {
            spot->second.alive.reset();
            spot->second.waits_for_reset = kind.boss;
            spot->second.respawn_ticks = gameplay_api::ticks_from_seconds(kind.respawn_seconds, timestep);
        }
    }
}

void remove_dead(World& world) {
    world.for_each_named_in_name_order<Dying>([&](Entity entity, Dying& dying) {
        if (world.has<engine_api::RemovePhysicsBody>(entity)) {
            return;
        }
        if (dying.ticks == 0) {
            world.add<engine_api::RemovePhysicsBody>(entity);
        } else {
            dying.ticks -= 1;
        }
    });
}

void age_drops(World& world) {
    world.for_each_named_in_name_order<DropAge, const gameplay_api::LootPile>(
        [&](Entity entity, DropAge& age, const gameplay_api::LootPile& pile) {
            if (world.has<engine_api::RetiredEntity>(entity) || world.has<engine_api::RemoveNetEntity>(entity)) {
                return;
            }
            age.ticks = age.ticks > 0 ? age.ticks - 1 : 0;
            const bool emptied = pile.items == 0 && !pile.opened_by.has_value();
            if (emptied || age.ticks == 0) {
                world.add<engine_api::RemoveNetEntity>(entity);
            }
        });
}

void reset_dungeons(World& world) {
    const std::vector<gameplay_api::DungeonReset> resets =
        gameplay_api::read_messages<gameplay_api::DungeonReset>(world);
    if (!gameplay_api::is_authority(world) || resets.empty()) {
        return;
    }
    const gameplay_api::MapAreas areas = world.resource<const gameplay_api::MapAreas>();
    const auto in_reset = [&](const Vec3& at) {
        const gameplay_api::Area* area = areas.at(at);
        return area != nullptr &&
               std::ranges::any_of(resets, [&](const auto& reset) { return reset.area == area->id; });
    };
    const std::vector<gameplay_api::MonsterSpot> spots = world.resource<const gameplay_api::MonsterSpots>().spots;
    for (const gameplay_api::MonsterSpot& spot : spots) {
        if (!in_reset(spot.feet)) {
            continue;
        }
        auto& lives = world.resource<SpotLives>().lives;
        const auto life = lives.find(spot.name);
        if (life != lives.end() && life->second.alive.has_value()) {
            const std::optional<Entity> body = combat_kit::named(world, *life->second.alive);
            if (body.has_value()) {
                world.add<engine_api::RemovePhysicsBody>(*body);
                world.remove<Brain>(*body);
            }
        }
        if (life != lives.end()) {
            life->second.alive.reset();
            life->second.respawn_ticks = 0;
            life->second.waits_for_reset = false;
        }
    }
    std::vector<Entity> drops;
    world.for_each_named_in_name_order<const DropAge, const engine_api::NetPose>(
        [&](Entity entity, const DropAge&, const engine_api::NetPose& pose) {
            if (!world.has<engine_api::RetiredEntity>(entity) && !world.has<engine_api::RemoveNetEntity>(entity) &&
                in_reset(pose.translation)) {
                drops.push_back(entity);
            }
        });
    for (const Entity drop : drops) {
        world.add<engine_api::RemoveNetEntity>(drop);
    }
}

}  // namespace retreat::modules_monsters
