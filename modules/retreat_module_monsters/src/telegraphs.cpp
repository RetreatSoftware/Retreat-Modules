// What every machine draws of an area kind's burst (port of `show_telegraphs` and `throw_fragments` in `burst.rs`): the
// ground telegraph while it winds up and the fragments its hit throws. Render only.
#include <array>
#include <format>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "looks_systems.hpp"
#include "looks_util.hpp"
#include "retreat_coresdk_math/scalar.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_monsters/animate.hpp"
#include "retreat_module_monsters/burst.hpp"
#include "retreat_module_monsters/config.hpp"
#include "retreat_module_monsters/monster.hpp"
#include "retreat_module_monsters/state.hpp"

namespace retreat::modules_monsters {

namespace {

using engine_api::DiscVisual;
using engine_api::Entity;
using engine_api::World;
namespace math = coresdk_math;

// The telegraph lies this far above the floor.
constexpr float telegraph_lift = 0.03F;
// The rim and the growing disc are drawn more solid than the full disc.
constexpr float rim_opacity_factor = 3.0F;
constexpr float growing_opacity_factor = 1.8F;
// The parts of a telegraph, the last part of their names (`<monster>/telegraph_<part>`).
constexpr std::array<const char*, 3> telegraph_parts{"circle", "rim", "growing"};

// The monsters (by name) whose telegraph this machine draws: Rust's `Local` of show_telegraphs, a local resource.
struct TelegraphsShown {  // NOLINT(bugprone-exception-escape): an implicit container move may allocate
    std::set<std::string, std::less<>> monsters{};
};

// The swing count each area monster (by name) had last frame: Rust's `Local` of throw_fragments, a local resource.
struct FragmentSwingsSeen {  // NOLINT(bugprone-exception-escape): an implicit container move may allocate
    std::map<std::string, std::uint32_t, std::less<>> swings{};
};

std::string telegraph_part_name(const std::string& monster, const char* part) {
    return std::format("{}/telegraph_{}", monster, part);
}

void despawn_named(World& world, const std::string& name) {
    if (const auto found = world.find_by_name(name)) {
        world.despawn(*found);
    }
}

Vec3 rgb(const Color3& color) {
    return {color[0], color[1], color[2]};
}

// One winding-up area monster's telegraph discs, in telegraph_parts' order, and where they lie.
struct TelegraphWanted {
    Entity monster{};
    std::string name;
    Vec3 feet{};
    std::array<DiscVisual, 3> discs{};
};

// The telegraph `monster` shows now, empty when none (not an area kind, not winding up, or dead).
std::optional<TelegraphWanted> telegraph_of(World& world, Entity entity, const Monster& monster) {
    const auto& config = world.resource<const MonstersConfig>();
    const MonsterKind* kind = config.kind(monster.kind);
    if (kind == nullptr || !kind->area) {
        return std::nullopt;
    }
    const auto* health = world.try_get<const gameplay_api::Health>(entity);
    if (monster.mode != Mode::Windup || (health != nullptr && !health->is_alive())) {
        return std::nullopt;
    }
    const MonsterArea& area = *kind->area;
    const Vec3 middle = world.get<const engine_api::Transform>(entity).translation;
    const Vec3 feet =
        kind->body(world.resource<const gameplay_api::CharacterSize>()).feet(middle) + Vec3{0.0F, telegraph_lift, 0.0F};
    float progress = 0.0F;
    const MonsterModel* model = config.model_of(*kind);
    const auto* animator = world.try_get<const MonsterAnimator>(entity);
    if (model != nullptr && animator != nullptr) {
        progress = attack_phase_progress(model->clips, *animator).value_or(0.0F);
    }
    const MonsterTelegraph& telegraph = area.telegraph;
    const Vec3 color = rgb(telegraph.color);
    const DiscVisual circle{.radius = area.radius, .inner_radius = 0.0F, .color = color, .opacity = telegraph.opacity};
    const DiscVisual rim{.radius = area.radius,
                         .inner_radius = area.radius - telegraph.rim,
                         .color = color,
                         .opacity = math::min_of(telegraph.opacity * rim_opacity_factor, 1.0F)};
    // A disc of radius 0 is invalid: the growing one starts at a hair.
    const DiscVisual growing{.radius = math::max_of(area.radius * progress, 0.01F),
                             .inner_radius = 0.0F,
                             .color = color,
                             .opacity = math::min_of(telegraph.opacity * growing_opacity_factor, 1.0F)};
    return TelegraphWanted{.monster = entity,
                           .name = std::string(world.name_of(entity).value_or("")),
                           .feet = feet,
                           .discs = {circle, rim, growing}};
}

void draw_telegraph(World& world, const TelegraphWanted& wanted, bool spawn) {
    for (std::size_t index = 0; index < telegraph_parts.size(); ++index) {
        const std::string name = telegraph_part_name(wanted.name, telegraph_parts.at(index));
        const DiscVisual& disc = wanted.discs.at(index);
        if (spawn) {
            const Entity part = spawn_part(world, name);
            world.add<engine_api::Transform>(part, transform_at(wanted.feet));
            world.add<DiscVisual>(part, disc);
            world.add<MonsterTelegraphOf>(part, MonsterTelegraphOf{.monster = wanted.monster});
            continue;
        }
        const auto part = world.find_by_name(name);
        if (!part) {
            continue;
        }
        auto* transform = world.try_get<engine_api::Transform>(*part);
        auto* visual = world.try_get<DiscVisual>(*part);
        if (transform == nullptr || visual == nullptr) {
            continue;
        }
        if (transform->translation != wanted.feet) {
            transform->translation = wanted.feet;
        }
        if (!same_disc(*visual, disc)) {
            *visual = disc;
        }
    }
}

}  // namespace

// Shows each winding-up area monster's ground telegraph and takes it away when the wind-up ends (every machine). The
// growing disc follows the attack clip's progress to its hit time (none without an animated model).
void show_telegraphs(World& world) {
    std::vector<TelegraphWanted> telegraphs;
    world.for_each_named_in_name_order<const Monster, const engine_api::Transform>(
        [&](Entity entity, const Monster& monster, const engine_api::Transform&) {
            if (world.has<engine_api::RetiredEntity>(entity)) {
                return;
            }
            if (auto wanted = telegraph_of(world, entity, monster)) {
                telegraphs.push_back(std::move(*wanted));
            }
        });
    const std::set<std::string, std::less<>> shown = world.init_resource<TelegraphsShown>().monsters;
    std::set<std::string, std::less<>> wanted_names;
    for (const TelegraphWanted& wanted : telegraphs) {
        draw_telegraph(world, wanted, !shown.contains(wanted.name));
        wanted_names.insert(wanted.name);
    }
    for (const std::string& monster : shown) {
        if (!wanted_names.contains(monster)) {
            for (const char* part : telegraph_parts) {
                despawn_named(world, telegraph_part_name(monster, part));
            }
        }
    }
    world.resource<TelegraphsShown>().monsters = std::move(wanted_names);
}

// Throws each area monster's fragments when its swing count rises (every machine; the first sight of a monster throws
// nothing), and flies and ends them.
void throw_fragments(World& world) {
    const float dt = frame_seconds(world);
    world.for_each_named_in_name_order<BurstFragment, engine_api::Transform>(
        [&](Entity entity, BurstFragment& fragment, engine_api::Transform& transform) {
            fragment.seconds_left -= dt;
            if (fragment.seconds_left <= 0.0F) {
                world.despawn(entity);
            } else {
                transform.translation = transform.translation + fragment.velocity * dt;
            }
        });

    struct Burst {
        Entity monster{};
        std::string name;
        std::uint32_t swings = 0;
        MonsterFragments pieces{};
        Vec3 feet{};
        float yaw = 0.0F;
    };
    const auto& config = world.resource<const MonstersConfig>();
    const auto& players = world.resource<const gameplay_api::CharacterSize>();
    const std::map<std::string, std::uint32_t, std::less<>> seen = world.init_resource<FragmentSwingsSeen>().swings;
    std::map<std::string, std::uint32_t, std::less<>> now;
    std::vector<Burst> bursts;
    world.for_each_named_in_name_order<const Monster, const engine_api::Transform>(
        [&](Entity entity, const Monster& monster, const engine_api::Transform& transform) {
            if (world.has<engine_api::RetiredEntity>(entity)) {
                return;
            }
            const std::string name(world.name_of(entity).value_or(""));
            now[name] = monster.swings;
            const auto before = seen.find(name);
            const bool rose = before != seen.end() && monster.swings > before->second;
            const MonsterKind* kind = config.kind(monster.kind);
            if (kind == nullptr || !kind->area || !rose) {
                return;
            }
            const auto* look = world.try_get<const gameplay_api::LookAngles>(entity);
            bursts.push_back({.monster = entity,
                              .name = name,
                              .swings = monster.swings,
                              .pieces = kind->area->fragments,
                              .feet = kind->body(players).feet(transform.translation),
                              .yaw = look != nullptr ? look->yaw : 0.0F});
        });
    for (const Burst& burst : bursts) {
        const float seconds = burst.pieces.flight / burst.pieces.speed;
        const std::vector<FragmentFlight> flights = fragment_flights(burst.pieces, burst.feet, burst.yaw);
        for (std::size_t index = 0; index < flights.size(); ++index) {
            const Entity piece = spawn_part(world, std::format("{}/fragment_{}_{}", burst.name, burst.swings, index));
            world.add<engine_api::Transform>(piece, transform_at(flights[index].from));
            world.add<engine_api::SphereVisual>(
                piece, engine_api::SphereVisual{
                           .radius = burst.pieces.radius, .color = rgb(burst.pieces.color), .glow = burst.pieces.glow});
            world.add<BurstFragment>(
                piece,
                BurstFragment{.monster = burst.monster, .velocity = flights[index].velocity, .seconds_left = seconds});
        }
    }
    world.resource<FragmentSwingsSeen>().swings = std::move(now);
}

}  // namespace retreat::modules_monsters
