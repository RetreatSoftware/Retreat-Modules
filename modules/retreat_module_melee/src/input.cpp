// This machine's attack and block buttons, turned into command lines (port of `input.rs`).
#include <optional>
#include <string>

#include "internal.hpp"
#include "retreat_combat_kit/aim.hpp"
#include "retreat_combat_kit/line_text.hpp"
#include "retreat_combat_kit/who.hpp"
#include "retreat_engine_api/analog_input.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_module_melee/combo.hpp"

namespace retreat::modules_melee {

void send_input(engine_api::World& world) {
    // A replay runs the recorded inputs; this tick's buttons are not new.
    if (world.resource<const engine_api::NetReplaying>().replaying) {
        return;
    }
    auto& memory = world.resource<MeleeInputMemory>();
    const auto* cursor = world.try_resource<engine_api::CursorCapture>();
    const bool cursor_wanted = cursor != nullptr && cursor->wanted;
    const auto& actions = world.resource<const engine_api::InputActions>();
    const bool attack_down = actions.is_held("melee_attack");
    const bool block_down = actions.is_held("melee_block");
    const combat_kit::Press attack = memory.attack.update(attack_down, cursor_wanted);
    memory.attack_buffered = memory.attack_buffered || attack.pressed;
    const auto body = combat_kit::local_body(world);
    if (!body) {
        memory.guard_asked.reset();
        memory.attack_buffered = false;
        return;
    }
    if (!combat_kit::is_alive(world, *body)) {
        memory.attack_buffered = false;
        return;
    }
    if (combat_kit::is_hit_stunned(world, *body)) {
        // Reeling from a hit: nothing is asked, and a press now does not swing after it. The guard is asked for again
        // once the stun ends (the stun dropped it).
        memory.attack_buffered = false;
        memory.guard_asked.reset();
        return;
    }
    const auto weapon = melee_weapon(world, *body);
    if (!weapon) {
        memory.attack_buffered = false;
        return;
    }
    const auto* guard = world.try_get<const gameplay_api::Guard>(*body);
    const bool raised = guard != nullptr && guard->raised;
    const bool want_guard = block_down && cursor_wanted && gameplay_api::holds_shield(world, *body);
    if (want_guard == raised) {
        memory.guard_asked.reset();
    } else if (memory.guard_asked != want_guard) {
        memory.guard_asked = want_guard;
        gameplay_api::issue(world, std::string("melee.guard ") + (want_guard ? "1" : "0"));
    }
    if (raised || want_guard) {
        memory.attack_buffered = false;
        return;
    }
    if (!attack.held && !memory.attack_buffered) {
        return;
    }
    const auto* current = world.try_get<const MeleeState>(*body);
    if (current == nullptr) {
        return;
    }
    // A queued line runs at the start of the next tick, after this tick's timers.
    const std::uint32_t ticks_until_run = world.resource<const engine_api::NetInputQueue>().accepting ? 1U : 0U;
    std::optional<ComboProgress> combo_then = current->combo;
    if (combo_then.has_value()) {
        combo_then = combo_then->advanced(ticks_until_run);
    }
    if (!next_step(combo_then).has_value()) {
        return;
    }
    const auto* vitals = world.try_get<const gameplay_api::Vitals>(*body);
    if (vitals != nullptr && vitals->stamina_milli < weapon->profile.cost * gameplay_api::milli) {
        memory.attack_buffered = false;
        return;
    }
    const auto* transform = world.try_get<const engine_api::Transform>(*body);
    const gameplay_api::Vec3 from = transform != nullptr ? transform->translation : gameplay_api::Vec3{};
    const double view_tick = combat_kit::view_tick_for(world, *body);
    const auto aim = combat_kit::aim_from_view(world, *body, from, weapon->profile.reach, view_tick);
    if (!aim) {
        return;
    }
    memory.attack_buffered = false;
    gameplay_api::issue(world, "melee.swing " + engine_api::display_number(aim->yaw) + " " +
                                   engine_api::display_number(aim->pitch) + " " +
                                   combat_kit::view_tick_text(view_tick));
}

}  // namespace retreat::modules_melee
