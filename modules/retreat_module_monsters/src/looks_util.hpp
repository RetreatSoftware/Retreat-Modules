// Small helpers of the render-only systems: comparing visuals before writing them (the C++ World has no change
// detection), spawning a local drawn part and choosing how an entity is drawn between ticks.
#pragma once

#include <string>

#include "report.hpp"
#include "retreat_engine_api/character_visual.hpp"
#include "retreat_engine_api/render_smoothing.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_engine_api/world.hpp"

namespace retreat::modules_monsters {

// A transform at `translation`, not turned, at scale 1 (Bevy's `Transform::from_translation`).
[[nodiscard]] inline engine_api::Transform transform_at(coresdk_math::Vec3 translation) {
    engine_api::Transform transform;
    transform.translation = translation;
    return transform;
}

[[nodiscard]] inline bool same_transform(const engine_api::Transform& a, const engine_api::Transform& b) {
    return a.translation == b.translation && a.rotation == b.rotation && a.scale == b.scale;
}

[[nodiscard]] inline bool same_disc(const engine_api::DiscVisual& a, const engine_api::DiscVisual& b) {
    return a.radius == b.radius && a.inner_radius == b.inner_radius && a.color == b.color && a.opacity == b.opacity;
}

[[nodiscard]] inline bool same_box(const engine_api::BoxVisual& a, const engine_api::BoxVisual& b) {
    return a.size == b.size && a.color == b.color && a.glow == b.glow;
}

[[nodiscard]] inline bool same_crystal(const engine_api::CrystalVisual& a, const engine_api::CrystalVisual& b) {
    return a.size == b.size && a.color == b.color && a.glow == b.glow;
}

[[nodiscard]] inline bool same_rect(const engine_api::GroundRectVisual& a, const engine_api::GroundRectVisual& b) {
    return a.size == b.size && a.color == b.color && a.opacity == b.opacity;
}

[[nodiscard]] inline bool same_glow(const engine_api::MaterialGlow& a, const engine_api::MaterialGlow& b) {
    if (a.factors.size() != b.factors.size()) {
        return false;
    }
    for (std::size_t index = 0; index < a.factors.size(); ++index) {
        if (a.factors[index].material != b.factors[index].material ||
            a.factors[index].factor != b.factors[index].factor) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] inline bool same_visual(const engine_api::CharacterVisual& a, const engine_api::CharacterVisual& b) {
    return a.model == b.model && a.scale == b.scale && a.offset == b.offset && a.yaw == b.yaw && a.clips == b.clips &&
           a.animation == b.animation;
}

// A local, render-only entity called `name` (unnamed, with a report, if the name is taken: it is still drawn).
[[nodiscard]] inline engine_api::Entity spawn_part(engine_api::World& world, const std::string& name) {
    const auto spawned = world.spawn_named(name);
    if (spawned) {
        return *spawned;
    }
    report_problem("cannot name a drawn part `" + name + "` (the name is taken); it is drawn unnamed");
    return world.spawn();
}

// A client draws `entity` from the server's past (RemoteInterpolation); the machine that decides the game smooths its
// corrections (RenderSmoothing). The engine decides poses only for entities with a DrawnPose: it starts where the
// entity is.
inline void draw_between_ticks(engine_api::World& world, engine_api::Entity entity, bool client) {
    if (client) {
        if (!world.has<engine_api::RemoteInterpolation>(entity)) {
            world.add<engine_api::RemoteInterpolation>(entity);
        }
    } else if (!world.has<engine_api::RenderSmoothing>(entity)) {
        world.add<engine_api::RenderSmoothing>(entity);
    }
    const auto* transform = world.try_get<const engine_api::Transform>(entity);
    if (transform != nullptr && !world.has<engine_api::DrawnPose>(entity)) {
        world.add<engine_api::DrawnPose>(
            entity, engine_api::DrawnPose{.translation = transform->translation, .rotation = transform->rotation});
    }
}

}  // namespace retreat::modules_monsters
