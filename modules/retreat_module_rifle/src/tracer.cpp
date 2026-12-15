// The shot's flash, tracer dots and sounds (port of tracer.rs).
#include "retreat_module_rifle/tracer.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <string>

#include "internal.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/visual_effects.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/sound.hpp"
#include "retreat_gameplay_api/weapon.hpp"
#include "retreat_module_rifle/config.hpp"
#include "retreat_weapon_kit/sound.hpp"

namespace retreat::modules_rifle {

namespace {

using gameplay_api::Vec3;

// The muzzle is this far from the eyes along the shot.
constexpr float muzzle_distance = 0.6F;
// Metres between two dots, and the most dots of one shot (long shots space them further).
constexpr float dot_spacing = 0.7F;
constexpr std::size_t most_dots = 32;
constexpr Vec3 tracer_color{1.0F, 0.85F, 0.35F};
constexpr float dot_radius = 0.065F;
constexpr std::uint32_t dot_ticks = 10;
constexpr float flash_radius = 0.2F;
constexpr std::uint32_t flash_ticks = 5;

}  // namespace

std::vector<Vec3> tracer_points(Vec3 muzzle, Vec3 end) {
    const float length = coresdk_math::length(end - muzzle);
    if (!(std::isfinite(length) && length > 0.0F)) {
        return {};
    }
    const auto dots = std::clamp(static_cast<std::size_t>(std::ceil(length / dot_spacing)), std::size_t{1}, most_dots);
    std::vector<Vec3> points;
    points.reserve(dots);
    for (std::size_t dot = 1; dot <= dots; ++dot) {
        const float share = static_cast<float>(dot) / static_cast<float>(dots);
        points.push_back(muzzle * (1.0F - share) + end * share);
    }
    return points;
}

void play_shot(engine_api::World& world, gameplay_api::PlayerId player, const RifleShot& shot,
               engine_api::EffectTime time) {
    const std::string id = std::format("rifle/{}/{}", player.value, shot.count);
    if (const auto& cue = world.resource<RifleConfig>().shot_sound) {
        world.resource<engine_api::SoundEvents>().play(cue->event(id, shot.from, time));
    }
    const Vec3 along = shot.to - shot.from;
    const float length = coresdk_math::length(along);
    if (!(std::isfinite(length) && length > 0.0F)) {
        return;
    }
    const Vec3 muzzle = shot.from + along * (std::min(muzzle_distance, length) / length);
    auto& effects = world.resource<engine_api::VisualEffects>();
    const auto effect = [&](std::string name, Vec3 position, float radius, std::uint32_t ticks) {
        effects.play(engine_api::VisualEffect{.id = std::move(name),
                                              .position = position,
                                              .radius = radius,
                                              .color = tracer_color,
                                              .glow = 3.0F,
                                              .ticks = ticks,
                                              .time = time});
    };
    effect(id + "/flash", muzzle, flash_radius, flash_ticks);
    const std::vector<Vec3> points = tracer_points(muzzle, shot.to);
    for (std::size_t dot = 0; dot < points.size(); ++dot) {
        effect(std::format("{}/{}", id, dot), points[dot], dot_radius, dot_ticks);
    }
}

// A client does not run the others' fire commands: it sees their shot count rise and shows the shot when its view of
// them gets there. The first count seen of a player shows nothing (it may be old).
void show_other_shots(engine_api::World& world) {
    const engine_api::NetLocalClient client = world.resource<engine_api::NetLocalClient>();
    if (!client.client_id) {
        return;
    }
    auto& seen = world.resource<RifleSeenShots>().counts;
    world.for_each_named_in_name_order<const gameplay_api::PlayerId, const RifleShot>(
        [&](engine_api::Entity entity, const gameplay_api::PlayerId& player, const RifleShot& shot) {
            if (world.has<engine_api::RetiredEntity>(entity)) {
                return;
            }
            const auto before = seen.find(player.value);
            const bool rose = before != seen.end() && shot.count > before->second;
            seen.insert_or_assign(player.value, shot.count);
            if (player.value != *client.client_id && rose) {
                play_shot(world, player, shot, gameplay_api::event_time(client, player));
            }
        });
}

// This machine's player hears its rifle reload.
void play_own_reload(engine_api::World& world) {
    const auto local = gameplay_api::local_player_id(world.resource<engine_api::NetLocalClient>(),
                                                     world.resource<gameplay_api::SoloPlayer>());
    const auto& config = world.resource<RifleConfig>();
    const gameplay_api::SoundCue* cue = config.reload_sound ? &*config.reload_sound : nullptr;
    world.for_each_named_in_name_order<const gameplay_api::PlayerId, const gameplay_api::Weapons, const RifleShot>(
        [&](engine_api::Entity entity, const gameplay_api::PlayerId& player, const gameplay_api::Weapons& weapons,
            const RifleShot& shot) {
            const gameplay_api::WeaponStatus* weapon = weapons.of(gameplay_api::WeaponKind::Rifle);
            if (!world.has<engine_api::RetiredEntity>(entity) && local == player && weapon != nullptr &&
                world.has<RifleState>(entity)) {
                weapon_kit::play_reload(world.resource<engine_api::SoundEvents>(), cue, player, *weapon, shot.count);
            }
        });
}

}  // namespace retreat::modules_rifle
