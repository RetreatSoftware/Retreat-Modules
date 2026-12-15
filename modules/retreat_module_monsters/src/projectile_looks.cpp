// How a monster's glob looks (port of `dress_monster_projectiles` and `shot_of` in `shots.rs`): a small glowing ball in
// its monster's colour, hidden once it ended (the flight plays the splash). Render only.
#include "looks_systems.hpp"
#include "looks_util.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_gameplay_api/projectile.hpp"
#include "retreat_module_monsters/config.hpp"
#include "retreat_module_monsters/monster.hpp"

namespace retreat::modules_monsters {

namespace {

using engine_api::Entity;
using engine_api::World;

constexpr Vec3 default_color{0.55F, 0.9F, 0.3F};
constexpr float default_glow = 2.0F;

// The projectile data of the monster named `shooter` (nullptr once that monster is gone: its glob keeps the default
// colour for the rest of its flight).
const MonsterProjectile* shot_of(World& world, const std::string& shooter) {
    const auto monster = world.find_by_name(shooter);
    if (!monster) {
        return nullptr;
    }
    const auto* found = world.try_get<const Monster>(*monster);
    if (found == nullptr) {
        return nullptr;
    }
    const MonsterKind* kind = world.resource<const MonstersConfig>().kind(found->kind);
    if (kind == nullptr || !kind->ranged) {
        return nullptr;
    }
    return &kind->ranged->projectile;
}

}  // namespace

// The C++ World has no change detection: a projectile without a sphere is a new one (dressed once), and HideVisuals
// follows `ended` every frame (written only when it differs).
void dress_monster_projectiles(World& world) {
    const bool client = world.resource<const engine_api::NetLocalClient>().client_id.has_value();
    world.for_each_named_in_name_order<const gameplay_api::Projectile>([&](Entity entity,
                                                                           const gameplay_api::Projectile& projectile) {
        if (projectile.source != gameplay_api::ProjectileSource::Monster) {
            return;
        }
        // Adding and removing other components keeps `projectile` valid (World contract: only removing this type
        // or despawning moves it).
        if (!world.has<engine_api::SphereVisual>(entity)) {
            const MonsterProjectile* shot = shot_of(world, projectile.shooter);
            const Vec3 color = shot != nullptr ? Vec3{shot->color[0], shot->color[1], shot->color[2]} : default_color;
            world.add<engine_api::SphereVisual>(
                entity,
                engine_api::SphereVisual{
                    .radius = projectile.radius, .color = color, .glow = shot != nullptr ? shot->glow : default_glow});
            draw_between_ticks(world, entity, client);
        }
        const bool hidden = world.has<engine_api::HideVisuals>(entity);
        if (projectile.ended > 0 && !hidden) {
            world.add<engine_api::HideVisuals>(entity);
        } else if (projectile.ended == 0 && hidden) {
            world.remove<engine_api::HideVisuals>(entity);
        }
    });
}

}  // namespace retreat::modules_monsters
