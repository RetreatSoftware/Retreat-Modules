// How monsters look (port of `looks.rs`): model or capsule, colour, hit flash and glow. Render only; a component is
// written only when it differs.
#include "retreat_module_monsters/looks.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "looks_systems.hpp"
#include "looks_util.hpp"
#include "retreat_engine_api/character_visual.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_monsters/config.hpp"
#include "retreat_module_monsters/monster.hpp"

namespace retreat::modules_monsters {

namespace {

using engine_api::Entity;
using engine_api::World;

constexpr Vec3 windup_color{1.0F, 0.15F, 0.1F};
constexpr Vec3 kindless_color{0.6F, 0.6F, 0.6F};

// The health each monster (by name) had last frame: Rust's `Local` of flash_hit_monsters, a local resource of the
// module.
struct MonsterHealthSeen {  // NOLINT(bugprone-exception-escape): an implicit container move may allocate
    std::map<std::string, std::uint32_t, std::less<>> health{};
};

Vec3 kind_color(const MonsterKind* kind) {
    return kind == nullptr ? kindless_color : Vec3{kind->color[0], kind->color[1], kind->color[2]};
}

// A modelled monster's visual: standing on its feet (the body's middle is the entity), facing its look, its animator's
// clips (none in its first frame: the animator starts next frame).
engine_api::CharacterVisual model_visual(const MonsterModel& model, const MonsterKind* kind,
                                         const gameplay_api::CharacterSize& body, float yaw,
                                         const MonsterAnimator* animator) {
    engine_api::CharacterVisual visual;
    visual.model = model.path;
    visual.scale = model.scale * (kind != nullptr ? kind->scale : 1.0F);
    visual.offset = Vec3{0.0F, -1.0F, 0.0F} * (body.height / 2.0F);
    visual.yaw = yaw + model.yaw;
    if (animator != nullptr) {
        visual.clips = animator->playback(model.clips);
    } else {
        visual.clips = {engine_api::ClipPlayback::loop(model.clips.idle.name)};
    }
    visual.animation = {.clips_from = model.clips_file, .masks = model.masks};
    return visual;
}

void dress_monster(World& world, Entity entity, const Monster& monster, bool client) {
    const auto& config = world.resource<const MonstersConfig>();
    const auto& at = world.get<const engine_api::Transform>(entity);
    std::optional<std::string> area;
    if (const auto* areas = world.try_resource<const gameplay_api::MapAreas>()) {
        if (const gameplay_api::Area* found = areas->at(at.translation)) {
            area = found->id.value;
        }
    }
    if (!monster_drawn_here(world.try_resource<const engine_api::WantedArtZones>(), area)) {
        // Its model and colour go (the engine removes the visual child, so the model is freed).
        world.remove<engine_api::CharacterVisual>(entity);
        world.remove<engine_api::EntityColor>(entity);
        return;
    }
    const MonsterKind* kind = config.kind(monster.kind);
    const MonsterModel* model = kind != nullptr ? config.model_of(*kind) : nullptr;
    const auto* look = world.try_get<const gameplay_api::LookAngles>(entity);
    const float yaw = look != nullptr ? look->yaw : 0.0F;
    const auto& players = world.resource<const gameplay_api::CharacterSize>();
    const gameplay_api::CharacterSize body = kind != nullptr ? kind->body(players) : players;
    engine_api::CharacterVisual wanted;
    if (model == nullptr) {
        wanted.yaw = yaw;
    } else {
        wanted = model_visual(*model, kind, body, yaw, world.try_get<const MonsterAnimator>(entity));
    }
    const bool tinted = model == nullptr || model->tinted;
    const auto* visual = world.try_get<const engine_api::CharacterVisual>(entity);
    if (visual == nullptr || !same_visual(*visual, wanted)) {
        world.add<engine_api::CharacterVisual>(entity, std::move(wanted));
    }
    if (tinted) {
        const Vec3 wanted_color = monster.mode == Mode::Windup ? windup_color : kind_color(kind);
        const auto* color = world.try_get<const engine_api::EntityColor>(entity);
        if (color == nullptr || color->color != wanted_color) {
            world.add<engine_api::EntityColor>(entity, engine_api::EntityColor{.color = wanted_color});
        }
        if (!world.has<engine_api::EntityColorFlat>(entity)) {
            world.add<engine_api::EntityColorFlat>(entity);
        }
    }
    draw_between_ticks(world, entity, client);
}

}  // namespace

bool monster_drawn_here(const engine_api::WantedArtZones* wanted, std::optional<std::string_view> area) {
    if (wanted != nullptr && area) {
        return wanted->is_wanted(*area);
    }
    return true;
}

engine_api::MaterialGlow monster_glow(const MonsterGlow& glow, const MonsterAnimator& animator,
                                      const MonsterClips& clips) {
    std::vector<MonsterGlowClip> playing;
    for (const engine_api::ClipPlayback& clip : animator.playback(clips)) {
        if (!clip.mask) {
            playing.push_back({.clip = clip.clip, .weight = clip.weight, .time = clip.time.value_or(0.0F)});
        }
    }
    const auto [full, dark] = glow.factors(glow_curve_value(glow, playing));
    engine_api::MaterialGlow shown;
    for (const std::string& material : glow.full_materials) {
        shown.factors.push_back({.material = material, .factor = full});
    }
    for (const std::string& material : glow.dark_materials) {
        shown.factors.push_back({.material = material, .factor = dark});
    }
    for (auto& [material, factor] : glow.own_factors(playing)) {
        shown.factors.push_back({.material = std::move(material), .factor = factor});
    }
    return shown;
}

void dress_monsters(World& world) {
    const bool client = world.resource<const engine_api::NetLocalClient>().client_id.has_value();
    world.for_each_named_in_name_order<const Monster>([&](Entity entity, const Monster& monster) {
        if (world.has<engine_api::RetiredEntity>(entity) || !world.has<engine_api::Transform>(entity)) {
            return;
        }
        // Dressing adds and removes only look components, so `monster` stays valid (World contract).
        dress_monster(world, entity, monster, client);
    });
}

// A monster whose health dropped flashes red then white (the engine's HitFlash), on every machine, from the shared
// health. The first sight of a monster is no hit.
void flash_hit_monsters(World& world) {
    std::map<std::string, std::uint32_t, std::less<>> now;
    const std::map<std::string, std::uint32_t, std::less<>> before = world.init_resource<MonsterHealthSeen>().health;
    world.for_each_named_in_name_order<const Monster, const gameplay_api::Health>(
        [&](Entity entity, const Monster&, const gameplay_api::Health& health) {
            if (world.has<engine_api::RetiredEntity>(entity)) {
                return;
            }
            const std::uint32_t current = health.current();
            const std::string name(world.name_of(entity).value_or(""));
            const auto seen = before.find(name);
            if (seen != before.end() && current < seen->second) {
                world.add<engine_api::HitFlash>(entity);
            }
            now[name] = current;
        });
    world.resource<MonsterHealthSeen>().health = std::move(now);
}

// Drives a model's glowing materials from its clips' glow curves (every machine, render only): the curves of the clips
// the whole body shows, mixed by weight, set the engine's MaterialGlow of the full materials (the whole curve) and the
// dark ones (its dark half).
void glow_monsters(World& world) {
    const auto& config = world.resource<const MonstersConfig>();
    world.for_each_named_in_name_order<const Monster, const MonsterAnimator>(
        [&](Entity entity, const Monster& monster, const MonsterAnimator& animator) {
            if (world.has<engine_api::RetiredEntity>(entity)) {
                return;
            }
            const MonsterKind* kind = config.kind(monster.kind);
            const MonsterModel* model = kind != nullptr ? config.model_of(*kind) : nullptr;
            if (model == nullptr || !model->glow) {
                return;
            }
            engine_api::MaterialGlow wanted = monster_glow(*model->glow, animator, model->clips);
            const auto* shown = world.try_get<const engine_api::MaterialGlow>(entity);
            if (shown == nullptr || !same_glow(*shown, wanted)) {
                world.add<engine_api::MaterialGlow>(entity, std::move(wanted));
            }
        });
}

}  // namespace retreat::modules_monsters
