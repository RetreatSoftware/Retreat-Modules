// Every living monster thinks, moves and maybe swings (Rust `brain.rs`, the systems; the pure rule is decide.cpp).
#include <algorithm>
#include <cmath>
#include <format>
#include <limits>

#include "flat.hpp"
#include "report.hpp"
#include "retreat_combat_kit/strike.hpp"
#include "retreat_combat_kit/who.hpp"
#include "retreat_coresdk_math/trig.hpp"
#include "retreat_engine_api/intangible.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_nav/nav_boxes.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_monsters/burst.hpp"
#include "retreat_module_monsters/decide.hpp"
#include "retreat_module_monsters/monster.hpp"
#include "retreat_module_monsters/shots.hpp"
#include "retreat_module_monsters/special_rules.hpp"
#include "systems.hpp"

namespace retreat::modules_monsters {

namespace {

using engine_api::Entity;
using engine_api::World;

// A path is found again this often, or when its goal moved farther than repath_distance.
constexpr std::uint32_t repath_ticks = 16;
constexpr float repath_distance = 1.0F;
// A path point counts as reached this near.
constexpr float point_reached = 0.3F;

struct PlayerSeen {
    Vec3 at;
};

void build_grids(World& world) {
    const std::vector<gameplay_api::MonsterSpot> spots = world.resource<const gameplay_api::MonsterSpots>().spots;
    const gameplay_api::MapAreas areas = world.resource<const gameplay_api::MapAreas>();
    if (spots.empty()) {
        return;
    }
    const std::vector<engine_nav::NavBox> boxes = engine_nav::nav_boxes_from_world(world);
    if (boxes.empty()) {
        return;
    }
    const gameplay_api::CharacterSize size = world.resource<const gameplay_api::CharacterSize>();
    const float cell = world.resource<const MonstersConfig>().nav_cell;
    std::map<std::string, engine_nav::NavGrid> grids;
    for (const gameplay_api::MonsterSpot& spot : spots) {
        const gameplay_api::Area* area = areas.at(spot.feet);
        if (area == nullptr || grids.contains(area->id.value)) {
            continue;
        }
        const engine_nav::NavGridSettings settings{.min = area->min,
                                                   .max = area->max,
                                                   .cell = cell,
                                                   .floor_y = spot.feet.y,
                                                   .agent_radius = size.radius,
                                                   .agent_height = size.height,
                                                   .step_height = 0.35F};
        auto grid = engine_nav::NavGrid::from_boxes(settings, boxes);
        if (grid) {
            grids.emplace(area->id.value, std::move(*grid));
        } else {
            report_problem(std::format("no navigation in area `{}`: {}", area->id.value, grid.error().message));
        }
    }
    AreaGrids& built = world.resource<AreaGrids>();
    built.grids = std::move(grids);
    built.built = true;
}

std::optional<float> yaw_towards(const Vec3& from, const Vec3& to) {
    const std::optional<Vec3> direction = try_normalize(level(to - from));
    if (!direction) {
        return std::nullopt;
    }
    return coresdk_math::arctangent2(-direction->x, -direction->z);
}

// The unit direction to walk this tick towards `goal` along the area's grid (a straight line without a grid or a path);
// empty when there.
std::optional<Vec3> step_towards(World& world, Brain& brain, const std::optional<std::string>& area,
                                 const Vec3& position, const Vec3& goal) {
    const engine_nav::NavGrid* grid = nullptr;
    if (area.has_value()) {
        const auto& grids = world.resource<const AreaGrids>().grids;
        if (const auto found = grids.find(*area); found != grids.end()) {
            grid = &found->second;
        }
    }
    const bool goal_moved = !brain.path_goal.has_value() || flat_distance(*brain.path_goal, goal) > repath_distance;
    brain.repath_ticks = brain.repath_ticks > 0 ? brain.repath_ticks - 1 : 0;
    if (goal_moved || brain.repath_ticks == 0 || brain.path.empty()) {
        const Vec3 floor{position.x, goal.y, position.z};
        std::optional<std::vector<Vec3>> found;
        if (grid != nullptr) {
            found = grid->find_path(floor, goal);
        }
        brain.path = found.has_value() ? std::move(*found) : std::vector<Vec3>{goal};
        brain.path_goal = goal;
        brain.repath_ticks = repath_ticks;
    }
    while (!brain.path.empty()) {
        if (flat_distance(brain.path.front(), position) > point_reached) {
            break;
        }
        brain.path.erase(brain.path.begin());
    }
    if (brain.path.empty()) {
        return std::nullopt;
    }
    return try_normalize(level(brain.path.front() - position));
}

std::uint32_t brain_age_of(World& world, Entity entity) {
    const Brain* brain = world.try_get<const Brain>(entity);
    return brain != nullptr ? brain->windup_age : 0;
}

std::optional<std::string> area_id_at(const gameplay_api::MapAreas& areas, const Vec3& at) {
    const gameplay_api::Area* area = areas.at(at);
    if (area == nullptr) {
        return std::nullopt;
    }
    return area->id.value;
}

struct MonsterToThink {
    std::string name;
    Entity entity;
    Monster monster;
    Vec3 position;
};

void think_about(World& world, const MonsterToThink& item, const gameplay_api::MapAreas& areas,
                 const MonstersConfig& config, engine_api::DurationNs timestep, const std::vector<Vec3>& players) {
    const MonsterKind* found_kind = config.kind(item.monster.kind);
    if (found_kind == nullptr) {
        return;
    }
    const MonsterKind kind = *found_kind;
    const Monster& monster = item.monster;
    const Entity entity = item.entity;
    const Vec3 position = item.position;
    const std::optional<std::string> area = area_id_at(areas, position);
    std::optional<Vec3> target;
    float nearest = std::numeric_limits<float>::infinity();
    for (const Vec3& at : players) {
        if (area_id_at(areas, at) != area) {
            continue;
        }
        const float distance = flat_distance(at, position);
        if (distance <= kind.notice_radius && (!target.has_value() || distance < nearest)) {
            // The first of equal distances stays (Rust min_by keeps the first minimum).
            target = at;
            nearest = distance;
        }
    }
    Brain brain = world.get<Brain>(entity);
    brain.cooldown = brain.cooldown > 0 ? brain.cooldown - 1 : 0;
    for (std::uint32_t& cooldown : brain.special_cooldowns) {
        cooldown = cooldown > 0 ? cooldown - 1 : 0;
    }
    brain.special_gap = brain.special_gap > 0 ? brain.special_gap - 1 : 0;
    // The special that runs, or the one that would start now (its target in its band).
    const bool running = monster.mode == Mode::Special || monster.mode == Mode::SpecialRecover;
    std::optional<std::size_t> chosen;
    if (running) {
        chosen = monster.special;
    } else if (target.has_value()) {
        chosen =
            pick_special(kind.specials, brain.special_cooldowns, brain.special_gap, flat_distance(position, *target));
    }
    const MonsterSpecial* chosen_special =
        chosen.has_value() && *chosen < kind.specials.size() ? &kind.specials[*chosen] : nullptr;
    Senses senses;
    senses.mode = monster.mode;
    senses.timer = brain.timer;
    senses.position = position;
    senses.home = brain.home;
    senses.target = target;
    senses.reach = kind.attack.reach;
    senses.leash = kind.leash_radius;
    senses.windup_ticks = gameplay_api::ticks_from_seconds(kind.attack.windup_seconds, timestep);
    senses.recover_ticks = gameplay_api::ticks_from_seconds(kind.attack.recover_seconds, timestep);
    senses.notice_ticks = gameplay_api::ticks_from_seconds(kind.notice_seconds, timestep);
    if (kind.ranged.has_value()) {
        senses.keep_distance = kind.ranged->keep_distance;
    }
    senses.commit_aim = kind.attack.commit_aim || kind.sweep.has_value() || kind.ranged.has_value() ||
                        kind.strike.has_value() || kind.area.has_value();
    senses.cooling = brain.cooldown > 0;
    if (chosen_special != nullptr) {
        senses.special =
            SpecialSenses{.min_range = chosen_special->min_range,
                          .max_range = chosen_special->max_range,
                          .hit_ticks = gameplay_api::ticks_from_seconds(chosen_special->hit_seconds, timestep),
                          .recover_ticks = gameplay_api::ticks_from_seconds(chosen_special->recover_seconds, timestep),
                          // Chosen only when ready (or already running).
                          .ready = true};
    }
    const Decision decision = decide(senses);
    brain.timer = decision.timer;
    const auto starts = [&](Mode mode) { return decision.mode == mode && monster.mode != mode; };
    if (starts(Mode::Windup) || starts(Mode::Special)) {
        brain.windup_age = 0;
        brain.bite_hits.clear();
        brain.releases.clear();
    } else if (monster.mode == Mode::Windup || monster.mode == Mode::Recover || monster.mode == Mode::Special ||
               monster.mode == Mode::SpecialRecover) {
        brain.windup_age += 1;
    }
    // The special's start: the target's feet (and with `spots` the nearest other players' in range) are marked, locked
    // until the hit.
    if (starts(Mode::Special) && chosen_special != nullptr) {
        const gameplay_api::CharacterSize players_size = world.resource<const gameplay_api::CharacterSize>();
        std::vector<Vec3> in_area_feet;
        for (const Vec3& at : players) {
            if (area_id_at(areas, at) == area) {
                in_area_feet.push_back(players_size.feet(at));
            }
        }
        const Vec3 feet = kind.body(world.resource<const gameplay_api::CharacterSize>()).feet(position);
        brain.marks.clear();
        if (target.has_value()) {
            brain.marks = special_marks(*chosen_special, feet, players_size.feet(*target), in_area_feet);
        }
        brain.relocated.reset();
        brain.special_struck.clear();
    }
    // Chasing runs; walking home and backing away each go at their own pace.
    float speed = kind.speed;
    if (decision.mode == Mode::Return) {
        speed = kind.speed_home();
    } else if (decision.mode == Mode::Back) {
        speed = kind.ranged.has_value() ? kind.ranged->back_speed : kind.speed;
    }
    Vec3 velocity{};
    if (decision.walk_to.has_value()) {
        const std::optional<Vec3> direction = step_towards(world, brain, area, position, *decision.walk_to);
        if (direction.has_value()) {
            velocity = *direction * speed;
        }
    } else {
        brain.path.clear();
        brain.path_goal.reset();
    }
    // It looks where it walks, except while backing away: a ranged monster keeps the player in front of it and steps
    // backwards (what its `walk_back` clip shows).
    std::optional<Vec3> face;
    if (velocity != Vec3{} && decision.mode != Mode::Back) {
        face = position + velocity;
    } else {
        face = decision.face;
    }
    Monster next = monster;
    next.mode = decision.mode;
    if (decision.swing) {
        next.swings += 1;
    }
    if (decision.special_hit) {
        next.specials += 1;
    }
    if (starts(Mode::Special) && chosen.has_value()) {
        next.special = static_cast<std::uint32_t>(*chosen);
    }
    const gameplay_api::LookAngles* look_found = world.try_get<const gameplay_api::LookAngles>(entity);
    const gameplay_api::LookAngles look = look_found != nullptr ? *look_found : gameplay_api::LookAngles{};
    float yaw = look.yaw;
    if (face.has_value()) {
        if (const std::optional<float> turned = yaw_towards(position, *face)) {
            yaw = *turned;
        }
    }
    world.add<Brain>(entity, brain);
    world.add<engine_api::PhysicsVelocitySet>(entity, engine_api::PhysicsVelocitySet{velocity});
    if (look.yaw != yaw) {
        world.add<gameplay_api::LookAngles>(entity, gameplay_api::LookAngles{.yaw = yaw, .pitch = 0.0F});
    }
    if (!(next == monster)) {
        world.add<Monster>(entity, next);
    }
    if (decision.heal) {
        if (gameplay_api::Health* health = world.try_get<gameplay_api::Health>(entity)) {
            // Home again: whole, and who hurt it before no longer counts.
            health->restore();
            world.remove<DamageTally>(entity);
        }
    }
    if (next.special < kind.specials.size()) {
        const MonsterSpecial& special = kind.specials[next.special];
        const gameplay_api::CharacterSize body = kind.body(world.resource<const gameplay_api::CharacterSize>());
        special_tick(world, entity, special, body, decision.mode, timestep);
        if (decision.special_hit) {
            const float cooldown = special_cooldown_seconds(special, item.name, next.specials);
            const float after_hit = special.last_hit_seconds() - special.hit_seconds;
            if (Brain* writable = world.try_get<Brain>(entity)) {
                const std::size_t index = next.special;
                if (writable->special_cooldowns.size() <= index) {
                    writable->special_cooldowns.resize(index + 1, 0);
                }
                writable->special_cooldowns[index] = gameplay_api::ticks_from_seconds(cooldown, timestep);
                writable->special_gap =
                    gameplay_api::ticks_from_seconds(after_hit + kind.special_gap_seconds, timestep);
            }
        }
    }
    const auto strength_of = [&]() {
        const Strength* strength = world.try_get<const Strength>(entity);
        return strength != nullptr ? strength->value : 1.0F;
    };
    if (decision.swing && kind.area.has_value()) {
        const std::uint32_t age = brain_age_of(world, entity);
        if (Brain* writable = world.try_get<Brain>(entity)) {
            writable->releases.push_back(age);
            writable->cooldown = gameplay_api::ticks_from_seconds(kind.area->cooldown_seconds, timestep);
        }
        const std::uint32_t damage = scaled(kind.attack.damage, strength_of());
        const gameplay_api::CharacterSize size = kind.body(world.resource<const gameplay_api::CharacterSize>());
        burst_hits(world, entity, position, size.feet(position), kind.area->radius, damage);
    } else if (decision.swing && kind.ranged.has_value()) {
        const std::uint32_t age = brain_age_of(world, entity);
        if (Brain* writable = world.try_get<Brain>(entity)) {
            writable->releases.push_back(age);
        }
        release_projectile(world, item.name, entity, position, yaw, kind, next.swings);
    } else if (decision.swing) {
        const gameplay_api::GroundAxes axes = gameplay_api::horizontal_axes(yaw);
        const SwingShape shape = swing_shape(kind, axes.forward, axes.right * -1.0F);
        const combat_kit::Swing swing{.attacker = entity,
                                      .origin = position,
                                      .forward = shape.forward,
                                      .arc_degrees = shape.arc_degrees,
                                      .reach = shape.reach,
                                      .radius = shape.radius,
                                      .rays = shape.rays,
                                      .damage = scaled(kind.attack.damage, strength_of()),
                                      .kind = gameplay_api::HitKind::Melee};
        (void)combat_kit::swing_hits(world, swing, 0.0);
    }
}

}  // namespace

void think(World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    if (!world.resource<const AreaGrids>().built) {
        build_grids(world);
    }
    const gameplay_api::MapAreas areas = world.resource<const gameplay_api::MapAreas>();
    const MonstersConfig config = world.resource<const MonstersConfig>();
    const engine_api::DurationNs timestep = world.resource<const engine_api::FixedTime>().timestep_ns();
    std::vector<Vec3> players;
    world.for_each_named_in_name_order<const engine_api::Transform, const gameplay_api::CombatFaction,
                                       const gameplay_api::Health>(
        [&](Entity entity, const engine_api::Transform& transform, const gameplay_api::CombatFaction& faction,
            const gameplay_api::Health& health) {
            if (world.has<engine_api::RetiredEntity>(entity) || world.has<engine_api::Intangible>(entity) ||
                world.has<engine_api::RemovePhysicsBody>(entity)) {
                return;
            }
            if (faction.kind == gameplay_api::CombatFaction::Kind::Player && health.is_alive()) {
                players.push_back(transform.translation);
            }
        });
    std::vector<MonsterToThink> monsters;
    world.for_each_named_in_name_order<const Monster, const gameplay_api::Health, const engine_api::Transform,
                                       const Brain>([&](Entity entity, const Monster& monster,
                                                        const gameplay_api::Health& health,
                                                        const engine_api::Transform& transform, const Brain&) {
        if (world.has<engine_api::RetiredEntity>(entity) || world.has<engine_api::RemovePhysicsBody>(entity) ||
            !health.is_alive()) {
            return;
        }
        monsters.push_back(
            MonsterToThink{std::string(world.name_of(entity).value_or("")), entity, monster, transform.translation});
    });
    for (const MonsterToThink& item : monsters) {
        think_about(world, item, areas, config, timestep, players);
    }
}

void log_bites(World& world) {
    for (const gameplay_api::HitApplied& hit : gameplay_api::read_messages<gameplay_api::HitApplied>(world)) {
        if (!hit.attacker.has_value()) {
            continue;
        }
        if (Brain* brain = world.try_get<Brain>(*hit.attacker)) {
            brain->bite_hits.push_back(brain->windup_age);
        }
    }
}

}  // namespace retreat::modules_monsters
