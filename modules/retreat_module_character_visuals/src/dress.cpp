// Giving every player its looks (port of `dress.rs`, `animate.rs`, `remote_facing.rs` and the system of `outfit.rs`).
// Render only. A component is written only when it differs.
#include <optional>
#include <utility>
#include <vector>

#include "retreat_engine_api/character_motion.hpp"
#include "retreat_engine_api/character_visual.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/render_smoothing.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_gameplay_api/camera_view.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/roster.hpp"
#include "retreat_gameplay_api/shown_actions.hpp"
#include "retreat_gameplay_api/shown_equipment.hpp"
#include "retreat_module_character_visuals/config.hpp"
#include "retreat_module_character_visuals/locomotion.hpp"
#include "systems.hpp"

namespace retreat::modules_character_visuals {

namespace {

using engine_api::CharacterVisual;
using engine_api::Entity;
using engine_api::World;
using gameplay_api::PlayerId;

// Where the character was drawn last frame.
struct DrawnBefore {
    coresdk_math::Vec3 position{};
};

[[nodiscard]] float frame_seconds(World& world) {
    const auto nanoseconds = world.resource<engine_api::VirtualTime>().delta_ns();
    return static_cast<float>(static_cast<double>(nanoseconds) / 1e9);
}

[[nodiscard]] std::vector<Entity> players_of(World& world) {
    std::vector<Entity> players;
    world.for_each_named_in_name_order<const PlayerId>([&](Entity entity, const PlayerId&) {
        if (!world.has<engine_api::RetiredEntity>(entity)) {
            players.push_back(entity);
        }
    });
    return players;
}

template <class T>
[[nodiscard]] T value_or_default(World& world, Entity entity) {
    const T* found = world.try_get<T>(entity);
    return found == nullptr ? T{} : *found;
}

[[nodiscard]] bool same_visual(const CharacterVisual& a, const CharacterVisual& b) {
    return a.model == b.model && a.scale == b.scale && a.offset.x == b.offset.x && a.offset.y == b.offset.y &&
           a.offset.z == b.offset.z && a.yaw == b.yaw && a.clips == b.clips && a.animation == b.animation;
}

[[nodiscard]] CharacterVisual visual_for(const CharacterVisualsConfig& config, gameplay_api::CharacterSize size,
                                         VisualMotion motion, coresdk_math::Vec3 velocity, const Animator* animator) {
    // The entity is the middle of the character; a model stands on its feet.
    const coresdk_math::Vec3 feet{0.0F, -(size.height / 2.0F), 0.0F};
    CharacterVisual visual;
    if (config.layered) {
        const LayeredAnimations& animations = config.layered->animations;
        visual.model = config.layered->path;
        visual.scale = config.layered->scale;
        visual.offset = feet;
        visual.yaw = motion.facing + config.layered->yaw;
        if (animator != nullptr) {
            visual.clips = animator->playback(animations);
        }
        visual.animation = {.clips_from = animations.clips_file, .masks = animations.masks};
    } else if (config.model) {
        visual.model = config.model->path;
        visual.scale = config.model->scale;
        visual.offset = feet;
        visual.yaw = motion.facing + config.model->yaw;
        visual.clips = clips_for(*config.model, motion.doing, velocity);
    } else {
        visual.yaw = motion.facing;
    }
    return visual;
}

// The dead are not drawn, unless a layered character plays its death; a machine with a player draws every character
// between ticks, and the others from the server's past states (what a lag-compensating weapon judges shots against).
void mark_player(World& world, Entity entity, const CharacterVisualsConfig& config, bool has_local, bool other) {
    const auto* health = world.try_get<gameplay_api::Health>(entity);
    const bool dead = !config.layered && health != nullptr && !health->is_alive();
    const bool hidden = world.has<engine_api::HideVisuals>(entity);
    if (dead && !hidden) {
        world.add<engine_api::HideVisuals>(entity);
    } else if (!dead && hidden) {
        world.remove<engine_api::HideVisuals>(entity);
    }
    if (has_local && !world.has<engine_api::RenderSmoothing>(entity)) {
        world.add<engine_api::RenderSmoothing>(entity, config.smoothing);
    }
    const bool remote = world.has<engine_api::RemoteInterpolation>(entity);
    if (other && !remote) {
        world.add<engine_api::RemoteInterpolation>(entity);
    } else if (!other && remote) {
        world.remove<engine_api::RemoteInterpolation>(entity);
    }
    // The engine decides poses only for entities with a `DrawnPose`; start it where the body is.
    const bool drawn_between_ticks = world.has<engine_api::RenderSmoothing>(entity) || other;
    const auto* transform = world.try_get<engine_api::Transform>(entity);
    if (drawn_between_ticks && transform != nullptr && !world.has<engine_api::DrawnPose>(entity)) {
        world.add<engine_api::DrawnPose>(
            entity, engine_api::DrawnPose{.translation = transform->translation, .rotation = transform->rotation});
    }
}

void dress_player(World& world, Entity entity, std::optional<PlayerId> local) {
    const CharacterVisualsConfig& config = world.resource<CharacterVisualsConfig>();
    const PlayerId player = world.get<PlayerId>(entity);
    const coresdk_math::Vec3 velocity = value_or_default<engine_api::PhysicsVelocity>(world, entity).linear;
    const auto* look = world.try_get<gameplay_api::LookAngles>(entity);
    const auto* motion = world.try_get<VisualMotion>(entity);
    const auto* ground = world.try_get<engine_api::CharacterGround>(entity);
    const float look_yaw = look == nullptr ? 0.0F : look->yaw;
    const float before = motion != nullptr ? motion->facing : look_yaw;
    const bool other = local.has_value() && *local != player;

    VisualMotion now;
    now.doing = locomotion_of(velocity, ground == nullptr ? std::nullopt : std::optional(ground->grounded), config);
    // A layered character faces where its player looks; another player otherwise turns with its drawn movement
    // (`face_remote_players`).
    if (config.layered) {
        now.facing = look != nullptr ? look_yaw : before;
    } else {
        now.facing = other ? before : facing_of(velocity, before, config);
    }
    const CharacterVisual wanted = visual_for(config, world.resource<gameplay_api::CharacterSize>(), now, velocity,
                                              world.try_get<Animator>(entity));

    if (motion == nullptr || *motion != now) {
        world.add<VisualMotion>(entity, now);
    }
    const auto* visual = world.try_get<CharacterVisual>(entity);
    if (visual == nullptr || !same_visual(*visual, wanted)) {
        world.add<CharacterVisual>(entity, wanted);
    }
    if (config.tint_players) {
        const auto color = world.resource<gameplay_api::PlayerRoster>().color(player);
        const coresdk_math::Vec3 tint{color.r, color.g, color.b};
        const auto* old = world.try_get<engine_api::EntityColor>(entity);
        if (old == nullptr || old->color.x != tint.x || old->color.y != tint.y || old->color.z != tint.z) {
            world.add<engine_api::EntityColor>(entity, engine_api::EntityColor{.color = tint});
        }
    } else if (world.has<engine_api::EntityColor>(entity)) {
        // The spawn gives a body the placeholder capsule's color; a game that keeps the model's own colors must not
        // see it tint the model (the Rust spawn put that color on the capsule mesh, which a model replaces).
        world.remove<engine_api::EntityColor>(entity);
    }
    if (config.flat_colors && !world.has<engine_api::EntityColorFlat>(entity)) {
        world.add<engine_api::EntityColorFlat>(entity);
    }
    mark_player(world, entity, config, local.has_value(), other);
}

}  // namespace

// Frame time is the virtual clock, so under a command script every frame is one fixed tick and the pictures are the
// same on every run.
void animate_layered_characters(World& world) {
    const CharacterVisualsConfig& config = world.resource<CharacterVisualsConfig>();
    if (!config.layered) {
        return;
    }
    const float dt = frame_seconds(world);
    for (const Entity entity : players_of(world)) {
        AnimatorInput input;
        input.velocity = value_or_default<engine_api::PhysicsVelocity>(world, entity).linear;
        input.facing = value_or_default<gameplay_api::LookAngles>(world, entity).yaw;
        const auto* ground = world.try_get<engine_api::CharacterGround>(entity);
        input.grounded = ground == nullptr || ground->grounded;
        if (const auto* health = world.try_get<gameplay_api::Health>(entity)) {
            input.health = health->current();
        }
        input.shown = value_or_default<gameplay_api::ShownActions>(world, entity);
        input.guard_raised = value_or_default<gameplay_api::Guard>(world, entity).raised;
        if (auto* animator = world.try_get<Animator>(entity)) {
            animator->step(config.layered->animations, input, dt);
        } else {
            Animator fresh;
            fresh.step(config.layered->animations, input, 0.0F);
            world.add<Animator>(entity, std::move(fresh));
        }
    }
}

void dress_players(World& world) {
    const auto local = gameplay_api::local_player_id(world.resource<engine_api::NetLocalClient>(),
                                                     world.resource<gameplay_api::SoloPlayer>());
    for (const Entity entity : players_of(world)) {
        dress_player(world, entity, local);
    }
}

// Keeps every player's `CharacterOutfit` equal to what it wears, as seen from its own eyes while it has
// `SeenFromEyes`.
void dress_outfits(World& world) {
    const CharacterVisualsConfig& config = world.resource<CharacterVisualsConfig>();
    if (config.item_looks.empty() && config.eye_view.empty()) {
        return;
    }
    for (const Entity entity : players_of(world)) {
        engine_api::CharacterOutfit wanted =
            outfit_for(value_or_default<gameplay_api::ShownEquipment>(world, entity), config.item_looks);
        if (world.has<gameplay_api::SeenFromEyes>(entity)) {
            wanted = eye_view_outfit(std::move(wanted), config.eye_view);
        }
        const auto* outfit = world.try_get<engine_api::CharacterOutfit>(entity);
        if (outfit == nullptr || *outfit != wanted) {
            world.add<engine_api::CharacterOutfit>(entity, std::move(wanted));
        }
    }
}

// Which way ANOTHER player faces, from how its drawn picture moves (see `facing_of_drawn_movement`).
void face_remote_players(World& world) {
    const CharacterVisualsConfig& config = world.resource<CharacterVisualsConfig>();
    if (config.layered) {
        return;  // a layered character faces where its player looks (`dress_players`)
    }
    const float model_yaw = config.model ? config.model->yaw : 0.0F;
    const float seconds = frame_seconds(world);
    for (const Entity entity : players_of(world)) {
        const auto* drawn = world.try_get<engine_api::DrawnPose>(entity);
        auto* motion = world.try_get<VisualMotion>(entity);
        auto* visual = world.try_get<CharacterVisual>(entity);
        if (!world.has<engine_api::RemoteInterpolation>(entity) || drawn == nullptr || motion == nullptr ||
            visual == nullptr) {
            continue;
        }
        if (const auto* before = world.try_get<DrawnBefore>(entity)) {
            const float facing =
                facing_of_drawn_movement(before->position, drawn->translation, seconds, motion->facing, config);
            if (facing != motion->facing) {
                motion->facing = facing;
                visual->yaw = facing + model_yaw;
            }
        }
        world.add<DrawnBefore>(entity, DrawnBefore{.position = drawn->translation});
    }
}

}  // namespace retreat::modules_character_visuals
