#include "retreat_weapon_kit/trigger.hpp"

#include <cmath>

#include "retreat_coresdk_math/trig.hpp"
#include "retreat_engine_api/analog_input.hpp"
#include "retreat_engine_api/game_camera.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/lag_compensation.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_view.hpp"
#include "retreat_engine_api/render_smoothing.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_weapon_kit/player.hpp"
#include "retreat_weapon_kit/rules.hpp"

namespace retreat::weapon_kit {

using gameplay_api::Vec3;

namespace {

// Rust's Vec3::try_normalize: empty when the length has no finite positive reciprocal.
std::optional<Vec3> try_normalize(Vec3 value) {
    const float reciprocal = 1.0F / coresdk_math::length(value);
    if (!(std::isfinite(reciprocal) && reciprocal > 0.0F)) {
        return std::nullopt;
    }
    return value * reciprocal;
}

// The server tick the others are drawn at, or 0 ("now") when this machine draws nobody from the server's past (no looks
// module, or no network): a rewind would then miss what is on screen.
double view_tick_of(engine_api::World& world, engine_api::Entity own) {
    bool others = false;
    for (const engine_api::Entity entity : world.holders_of<engine_api::RemoteInterpolation>()) {
        others = others || entity != own;
    }
    return others ? world.resource<engine_api::NetViewTick>().view.value_or(0.0) : 0.0;
}

// From the eyes to what the center of the camera shows; without a camera, the player's view.
std::optional<gameplay_api::LookAngles> aim_of(engine_api::World& world, engine_api::Entity own, float range,
                                               double view_tick) {
    const auto* transform = world.try_get<const engine_api::Transform>(own);
    if (transform == nullptr) {
        return std::nullopt;
    }
    const Vec3 eye = world.resource<gameplay_api::CharacterSize>().eye(transform->translation);
    // The first camera by name.
    std::optional<engine_api::GameCamera> camera;
    world.for_each_named_in_name_order<const engine_api::GameCamera>(
        [&camera](engine_api::Entity, const engine_api::GameCamera& found) {
            if (!camera) {
                camera = found;
            }
        });
    if (!camera) {
        const auto* look = world.try_get<const gameplay_api::LookAngles>(own);
        return look != nullptr ? std::optional(*look) : std::nullopt;
    }
    const auto forward = try_normalize(camera->target - camera->position);
    if (!forward) {
        return std::nullopt;
    }
    // Starts level with the eyes: what is between the camera and the player is not a target.
    const float along = coresdk_math::dot(eye - camera->position, *forward);
    const Vec3 start = camera->position + (*forward * coresdk_math::max_of(along, 0.0F));
    engine_api::RayCast cast{
        .origin = start, .direction = *forward, .max_distance = range, .exclude = dead_players(world)};
    cast.exclude.push_back(own);
    const auto hit = engine_api::cast_ray_at(world, cast, view_tick);
    return aim_angles(eye, hit ? hit->point : start + (*forward * range));
}

}  // namespace

bool TriggerMemory::fires(bool fire_held, bool cursor_wanted) {
    if (fire_held && cursor_wanted && !cursor_was_wanted_) {
        swallowed_ = true;
    }
    cursor_was_wanted_ = cursor_wanted;
    swallowed_ = swallowed_ && fire_held;
    return fire_held && !swallowed_;
}

bool TriggerMemory::reload_pressed(bool reload_held) {
    const bool pressed = reload_held && !reload_was_down_;
    reload_was_down_ = reload_held;
    return pressed;
}

std::optional<TriggerOrder> pull_trigger(engine_api::World& world, const Trigger& trigger, CooldownReader cooldown,
                                         TriggerMemory& memory) {
    const auto* cursor = world.try_resource<engine_api::CursorCapture>();
    const bool cursor_wanted = cursor != nullptr && cursor->wanted;
    const auto& actions = world.resource<engine_api::InputActions>();
    const bool fire_held = actions.is_held(trigger.fire_action);
    const bool reload_held = actions.is_held(trigger.reload_action);
    const bool fire = memory.fires(fire_held, cursor_wanted);
    const bool reload_pressed = memory.reload_pressed(reload_held);
    if (!fire && !reload_pressed) {
        return std::nullopt;
    }
    const auto local = gameplay_api::local_player_id(world.resource<engine_api::NetLocalClient>(),
                                                     world.resource<gameplay_api::SoloPlayer>());
    if (!local) {
        return std::nullopt;
    }
    const auto character = gameplay_api::character_of(world, *local);
    if (!character || !may_fight(world, *character)) {
        return std::nullopt;
    }
    const auto* weapons = world.try_get<const gameplay_api::Weapons>(*character);
    const gameplay_api::WeaponStatus* found = weapons != nullptr ? weapons->of(trigger.kind) : nullptr;
    if (found == nullptr) {
        return std::nullopt;
    }
    const gameplay_api::WeaponStatus weapon = *found;
    const auto* inventory = world.try_get<const gameplay_api::Inventory>(*character);
    const auto& catalog = world.resource<gameplay_api::ItemCatalog>();
    if (!gameplay_api::owns_weapon(inventory, catalog, trigger.kind)) {
        return std::nullopt;
    }
    const auto reserve = gameplay_api::reserve_of(inventory, catalog, trigger.kind);
    const auto ticks_left = cooldown(world, *character);
    if (!ticks_left) {
        return std::nullopt;
    }
    // A queued line runs at the start of the next tick, after this tick's timers.
    const std::uint32_t ticks_until_run = world.resource<engine_api::NetInputQueue>().accepting ? 1U : 0U;
    const bool can_reload = weapon.reload_ticks_left == 0 && weapon.ammo < weapon.magazine;
    if (reload_pressed && can_reload && reserve != 0U) {
        return TriggerOrder{.kind = TriggerOrder::Kind::Reload, .aim = {}, .view_tick = 0.0};
    }
    if (fire && ready_to_send(weapon, *ticks_left, ticks_until_run, reserve)) {
        const double view_tick = view_tick_of(world, *character);
        const auto aim = aim_of(world, *character, trigger.range, view_tick);
        if (aim) {
            return TriggerOrder{.kind = TriggerOrder::Kind::Fire, .aim = *aim, .view_tick = view_tick};
        }
    }
    return std::nullopt;
}

std::optional<gameplay_api::LookAngles> aim_angles(Vec3 eye, Vec3 target) {
    const auto direction = try_normalize(target - eye);
    if (!direction) {
        return std::nullopt;
    }
    return gameplay_api::LookAngles{.yaw = coresdk_math::arctangent2(-direction->x, -direction->z),
                                    .pitch = coresdk_math::arcsine(coresdk_math::clamp(direction->y, -1.0F, 1.0F))};
}

}  // namespace retreat::weapon_kit
