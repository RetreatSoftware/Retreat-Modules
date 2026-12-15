// Draws each special's telegraph on every spot from its start to that spot's hit, and what follows the hits (boulders,
// dust, crystals, a box's flash, a shockwave's ring) until it is over (from the spots kept here once the shared marks
// go), then takes it away (port of `show_marks` in `special.rs`; every machine, render only).
#include <format>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "looks_systems.hpp"
#include "looks_util.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_monsters/marks.hpp"

namespace retreat::modules_monsters {

namespace {

using engine_api::Entity;
using engine_api::World;
using Kind = PartVisual::Kind;

// The parts each monster (by name) shows: Rust's `Local` of show_marks, a local resource of the module.
struct MarksShown {  // NOLINT(bugprone-exception-escape): an implicit container move may allocate
    std::map<std::string, MarkParts, std::less<>> monsters{};
};

// What show_marks reads of one monster, copied before it spawns or despawns anything.
struct MarkedMonster {
    Entity entity{};
    std::string name;
    Monster monster{};
    Vec3 middle{};
    std::optional<MonsterMark> mark{};
    std::optional<float> clock{};
};

std::string part_name(const std::string& monster, const std::string& part) {
    return std::format("{}/{}", monster, part);
}

void despawn_parts(World& world, const std::string& monster, const std::vector<std::string>& parts) {
    for (const std::string& part : parts) {
        if (const auto found = world.find_by_name(part_name(monster, part))) {
            world.despawn(*found);
        }
    }
}

void spawn_mark_part(World& world, Entity monster, const std::string& monster_name, const MarkPart& part) {
    const Entity spawned = spawn_part(world, part_name(monster_name, part.name));
    world.add<engine_api::Transform>(spawned, part.transform);
    world.add<MonsterMarkOf>(spawned, MonsterMarkOf{.monster = monster});
    const PartVisual& visual = part.visual;
    switch (visual.kind) {
        case Kind::Circle:
            world.add<engine_api::DiscVisual>(spawned, visual.disc);
            world.add<MonsterMarkCircle>(spawned);
            break;
        case Kind::Rim:
            world.add<engine_api::DiscVisual>(spawned, visual.disc);
            break;
        case Kind::Crack:
        case Kind::Chip:
            world.add<engine_api::BoxVisual>(spawned, visual.box);
            break;
        case Kind::Rock:
            world.add<engine_api::BoxVisual>(spawned, visual.box);
            world.add<MonsterRock>(spawned);
            break;
        case Kind::Dust:
            world.add<engine_api::DiscVisual>(spawned, visual.disc);
            world.add<MonsterDust>(spawned);
            break;
        case Kind::Area:
            world.add<engine_api::GroundRectVisual>(spawned, visual.rect);
            world.add<MonsterMarkCircle>(spawned);
            break;
        case Kind::Strip:
            world.add<engine_api::GroundRectVisual>(spawned, visual.rect);
            break;
        case Kind::Crystal:
            world.add<engine_api::CrystalVisual>(spawned, visual.crystal);
            world.add<MonsterCrystal>(spawned);
            break;
        case Kind::Ring:
            world.add<engine_api::DiscVisual>(spawned, visual.disc);
            world.add<MonsterShockwaveRing>(spawned);
            break;
    }
}

// Writes `wanted` into `current` when it differs (the C++ World has no change detection).
template <class T, class Same>
void update_if_changed(T* current, const T& wanted, Same same) {
    if (current != nullptr && !same(*current, wanted)) {
        *current = wanted;
    }
}

void update_mark_part(World& world, const std::string& monster_name, const MarkPart& part) {
    const auto found = world.find_by_name(part_name(monster_name, part.name));
    if (!found) {
        return;
    }
    auto* transform = world.try_get<engine_api::Transform>(*found);
    if (transform != nullptr && !same_transform(*transform, part.transform)) {
        *transform = part.transform;
    }
    const PartVisual& visual = part.visual;
    switch (visual.kind) {
        case Kind::Circle:
        case Kind::Rim:
        case Kind::Dust:
        case Kind::Ring:
            update_if_changed(world.try_get<engine_api::DiscVisual>(*found), visual.disc, same_disc);
            break;
        case Kind::Crack:
        case Kind::Rock:
        case Kind::Chip:
            update_if_changed(world.try_get<engine_api::BoxVisual>(*found), visual.box, same_box);
            break;
        case Kind::Crystal:
            update_if_changed(world.try_get<engine_api::CrystalVisual>(*found), visual.crystal, same_crystal);
            break;
        case Kind::Area:
        case Kind::Strip:
            update_if_changed(world.try_get<engine_api::GroundRectVisual>(*found), visual.rect, same_rect);
            break;
    }
}

std::vector<MarkedMonster> marked_monsters(World& world) {
    std::vector<MarkedMonster> found;
    world.for_each_named_in_name_order<const Monster, const engine_api::Transform>(
        [&](Entity entity, const Monster& monster, const engine_api::Transform& transform) {
            if (world.has<engine_api::RetiredEntity>(entity)) {
                return;
            }
            const auto* health = world.try_get<const gameplay_api::Health>(entity);
            if (health != nullptr && !health->is_alive()) {
                return;
            }
            const auto* mark = world.try_get<const MonsterMark>(entity);
            found.push_back({.entity = entity,
                             .name = std::string(world.name_of(entity).value_or("")),
                             .monster = monster,
                             .middle = transform.translation,
                             .mark = mark != nullptr ? std::optional(*mark) : std::nullopt,
                             .clock = special_seconds(world.try_get<const MonsterAnimator>(entity))});
        });
    return found;
}

}  // namespace

void show_marks(World& world) {
    const float seconds_this_frame = frame_seconds(world);
    const auto& config = world.resource<const MonstersConfig>();
    const auto& players = world.resource<const gameplay_api::CharacterSize>();
    std::map<std::string, MarkParts, std::less<>> shown = std::move(world.init_resource<MarksShown>().monsters);
    std::map<std::string, MarkParts, std::less<>> wanted;
    for (const MarkedMonster& marked : marked_monsters(world)) {
        const MonsterKind* kind = config.kind(marked.monster.kind);
        if (kind == nullptr || marked.monster.special >= kind->specials.size()) {
            continue;
        }
        const MonsterSpecial& special = kind->specials[marked.monster.special];
        const Vec3 feet = kind->body(players).feet(marked.middle);
        const auto kept = shown.find(marked.name);
        std::optional<MarkParts> now =
            shown_special(kept != shown.end() ? &kept->second : nullptr, marked.monster, special,
                          marked.mark ? &*marked.mark : nullptr, feet, marked.clock, seconds_this_frame);
        if (!now) {
            continue;
        }
        const std::vector<MarkPart> parts = mark_parts(special, now->feet, now->spots, now->seconds);
        std::vector<std::string> names;
        names.reserve(parts.size());
        for (const MarkPart& part : parts) {
            names.push_back(part.name);
        }
        if (kept != shown.end() && kept->second.names == names) {
            for (const MarkPart& part : parts) {
                update_mark_part(world, marked.name, part);
            }
        } else {
            // A new list of parts (the rocks begin, a spot more): spawned again.
            if (kept != shown.end()) {
                despawn_parts(world, marked.name, kept->second.names);
            }
            for (const MarkPart& part : parts) {
                spawn_mark_part(world, marked.entity, marked.name, part);
            }
        }
        if (kept != shown.end()) {
            shown.erase(kept);
        }
        now->names = std::move(names);
        wanted[marked.name] = std::move(*now);
    }
    for (const auto& [monster, parts] : shown) {
        despawn_parts(world, monster, parts.names);
    }
    world.resource<MarksShown>().monsters = std::move(wanted);
}

}  // namespace retreat::modules_monsters
