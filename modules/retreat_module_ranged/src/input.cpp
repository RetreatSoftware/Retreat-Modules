// This machine's attack button with a bow or staff, turned into `ranged.shoot` (port of `send_input`).
#include <string>

#include "internal.hpp"
#include "retreat_combat_kit/aim.hpp"
#include "retreat_combat_kit/who.hpp"
#include "retreat_engine_api/analog_input.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/combat.hpp"

namespace retreat::modules_ranged {

void send_input(engine_api::World& world) {
    // A replay runs the recorded inputs; this tick's buttons are not new.
    if (world.resource<const engine_api::NetReplaying>().replaying) {
        return;
    }
    const auto* cursor = world.try_resource<engine_api::CursorCapture>();
    const bool cursor_wanted = cursor != nullptr && cursor->wanted;
    const bool down = world.resource<const engine_api::InputActions>().is_held("ranged_attack");
    const combat_kit::Press press = world.resource<RangedInputMemory>().attack.update(down, cursor_wanted);
    if (!press.held) {
        return;
    }
    const auto body = combat_kit::local_body(world);
    if (!body || !combat_kit::is_alive(world, *body) || combat_kit::is_hit_stunned(world, *body)) {
        return;
    }
    const auto weapon = ranged_weapon(world, *body);
    if (!weapon) {
        return;
    }
    const auto* state = world.try_get<const RangedState>(*body);
    if (state == nullptr) {
        return;
    }
    const std::uint32_t ticks_until_run = world.resource<const engine_api::NetInputQueue>().accepting ? 1U : 0U;
    const auto* vitals = world.try_get<const gameplay_api::Vitals>(*body);
    const std::uint32_t cost = weapon->second.cost * gameplay_api::milli;
    const bool can_pay = vitals == nullptr || (weapon->second.style == gameplay_api::WeaponStyle::Staff
                                                   ? vitals->mana_milli >= cost
                                                   : vitals->stamina_milli >= cost);
    if (state->cooldown_ticks > ticks_until_run || !can_pay) {
        return;
    }
    const auto* transform = world.try_get<const engine_api::Transform>(*body);
    const gameplay_api::Vec3 from =
        (transform != nullptr ? transform->translation : gameplay_api::Vec3{}) + gameplay_api::Vec3{0.0F, shot_height, 0.0F};
    const auto aim = combat_kit::aim_from_view(world, *body, from, weapon->second.reach, 0.0);
    if (!aim) {
        return;
    }
    gameplay_api::issue(world, "ranged.shoot " + engine_api::display_number(aim->yaw) + " " +
                                   engine_api::display_number(aim->pitch));
}

}  // namespace retreat::modules_ranged
