// What a special does this tick where the game is decided (Rust `special_tick`): marks shared, relocation, the hit of
// every spot in its own tick, and the marks gone after the last damage.
#include <algorithm>

#include "retreat_engine_api/intangible.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_monsters/burst.hpp"
#include "retreat_module_monsters/special_rules.hpp"
#include "systems.hpp"

namespace retreat::modules_monsters {

void special_tick(engine_api::World& world, engine_api::Entity entity, const MonsterSpecial& special,
                  const gameplay_api::CharacterSize& body, Mode mode, engine_api::DurationNs timestep_ns) {
    const Brain* found = world.try_get<const Brain>(entity);
    if (found == nullptr) {
        return;
    }
    const Brain brain = *found;
    if (brain.marks.empty()) {
        return;
    }
    const std::uint32_t age = brain.windup_age;
    const auto ticks = [&](float seconds) { return gameplay_api::ticks_from_seconds(seconds, timestep_ns); };
    const MonsterMark shared{brain.marks};
    const MonsterMark* shown = world.try_get<const MonsterMark>(entity);
    if (shown == nullptr || !(*shown == shared)) {
        world.add<MonsterMark>(entity, shared);
    }
    const Vec3 up{0.0F, 1.0F, 0.0F};
    if (mode == Mode::Special) {
        if (special.relocate.has_value()) {
            const MonsterRelocate& relocate = *special.relocate;
            const Vec3 mark = brain.marks[0];
            if (age == ticks(relocate.intangible_from)) {
                world.add<engine_api::Intangible>(entity);
            }
            if (age == ticks(relocate.move_at)) {
                world.add<engine_api::PhysicsTeleport>(entity,
                                                       engine_api::PhysicsTeleport{mark + up * (body.height / 2.0F)});
                if (Brain* writable = world.try_get<Brain>(entity)) {
                    writable->relocated = std::make_pair(age, mark);
                }
            }
            if (age == ticks(relocate.intangible_until)) {
                world.remove<engine_api::Intangible>(entity);
            }
        }
        return;
    }
    const std::uint32_t hit_ticks = ticks(special.hit_seconds);
    if (age == hit_ticks && special.relocate.has_value()) {
        world.remove<engine_api::Intangible>(entity);
    }
    const engine_api::Transform* transform = world.try_get<const engine_api::Transform>(entity);
    const Vec3 feet = transform != nullptr ? body.feet(transform->translation) : Vec3{};
    const Strength* strength = world.try_get<const Strength>(entity);
    const std::uint32_t damage = scaled(special.damage, strength != nullptr ? strength->value : 1.0F);
    const auto middle_of = [&](const Vec3& spot) { return spot + up * (body.height / 2.0F); };
    std::vector<engine_api::Entity> struck = brain.special_struck;
    bool released = false;
    switch (special.area.kind) {
        case MonsterSpecialArea::Kind::Circles: {
            const std::vector<Vec3> spots = spots_in_order(special, feet, brain.marks);
            std::vector<std::pair<Vec3, Vec3>> due;  // middle, feet
            for (std::size_t index = 0; index < spots.size(); ++index) {
                if (age == ticks(spot_hit_seconds(special, index))) {
                    due.emplace_back(middle_of(spots[index]), spots[index]);
                }
            }
            if (!due.empty()) {
                released = true;
                const float radius = special.radius;
                const std::vector<engine_api::Entity> hit =
                    area_hits_where(world, entity, damage, struck, [&](const Vec3& at) {
                        std::vector<Vec3> sources;
                        for (const auto& [middle, spot] : due) {
                            if (in_burst(spot, radius, at)) {
                                sources.push_back(middle);
                            }
                        }
                        return sources;
                    });
                struck.insert(struck.end(), hit.begin(), hit.end());
            }
            break;
        }
        case MonsterSpecialArea::Kind::Box: {
            if (age == hit_ticks) {
                released = true;
                const Vec3 spot = brain.marks[0];
                const Vec3 from = middle_of(feet);
                const float length = special.area.length;
                const float width = special.area.width;
                const std::vector<engine_api::Entity> hit =
                    area_hits_where(world, entity, damage, struck, [&](const Vec3& at) {
                        std::vector<Vec3> sources;
                        if (in_special_box(feet, spot, length, width, at)) {
                            sources.push_back(from);
                        }
                        return sources;
                    });
                struck.insert(struck.end(), hit.begin(), hit.end());
            }
            break;
        }
        case MonsterSpecialArea::Kind::Shockwave: {
            // Its releases: the hit (the wave starts) and every tick it reached someone.
            released = age == hit_ticks;
            const float seconds_per_tick = static_cast<float>(static_cast<double>(timestep_ns) / 1.0e9);
            const float since_hit = (static_cast<float>(age) - static_cast<float>(hit_ticks)) * seconds_per_tick;
            if (const std::optional<float> front = shockwave_front(special.area.wave, special.radius, since_hit)) {
                const Vec3 centre = brain.marks[0];
                const Vec3 from = middle_of(centre);
                const gameplay_api::CharacterSize players = world.resource<const gameplay_api::CharacterSize>();
                const MonsterShockwave wave = special.area.wave;
                const float reach_front = *front;
                const std::vector<engine_api::Entity> hit =
                    area_hits_where(world, entity, damage, struck, [&](const Vec3& at) {
                        std::vector<Vec3> sources;
                        if (shockwave_reaches(wave, centre, reach_front, players.feet(at))) {
                            sources.push_back(from);
                        }
                        return sources;
                    });
                released = released || !hit.empty();
                struck.insert(struck.end(), hit.begin(), hit.end());
            }
            break;
        }
    }
    const bool over = age >= ticks(special.last_hit_seconds()) || mode != Mode::SpecialRecover;
    if (Brain* writable = world.try_get<Brain>(entity)) {
        if (released) {
            writable->releases.push_back(age);
        }
        writable->special_struck = std::move(struck);
        if (over) {
            writable->marks.clear();
        }
    }
    if (over) {
        world.remove<MonsterMark>(entity);
    }
}

}  // namespace retreat::modules_monsters
