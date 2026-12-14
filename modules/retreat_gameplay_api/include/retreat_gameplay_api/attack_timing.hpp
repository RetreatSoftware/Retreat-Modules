// When an attack's effect happens: at its animation's hit time (port of `attack_timing.rs`). The attack starts at the
// command (cost, cooldown, the animation, ShownActions); its damage, projectile or ability effect waits
// PendingHit::ticks_left fixed ticks and then happens where the game is decided (projectiles also predicted on the
// attacker's client).
//
// Rules every attacking module follows (`melee`, `ranged`, `abilities`):
// - The delay is the clip's hit time scaled by the playback rate: a share of the weapon's attack time for weapons
//   (AttackTiming fractions, rate = clip length / attack time), seconds for abilities (their clips play at rate 1).
//   The default game data is 0: at once.
// - Cost (stamina, mana) and cooldown are spent at the start and never refunded.
// - The aim (yaw, pitch) is the one sent with the command; the origin is where the attacker stands when the hit
//   happens; targets are judged where they are then (lag compensation from the attacker's view tick moved on by the
//   same delay), so a dodge out of reach or a guard raised before the hit time counts.
// - A pending hit is cancelled (it never lands) when its attacker dies, is removed, raises a guard, or takes damage
//   before the hit time (any hit that takes hit points interrupts weapon attacks and abilities alike; cost and
//   cooldown stay spent; a blocked hit takes none). Each attacking module reads HitApplied in gameplay.rewards, so a
//   hit due in the very tick of the damage still lands. The character's hit reaction replaces the attack's animation,
//   and while it lasts (HitStun) no attack, guard or ability starts and the character cannot move.
#pragma once

#include <bit>
#include <cstdint>
#include <expected>
#include <optional>
#include <type_traits>
#include <utility>

#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/shown_actions.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::gameplay_api {

// The game's hit times (a resource; the default is 0 everywhere: effects happen at the command).
struct AttackTiming {
    // Share (0 to 1) of the attack time after which the hit lands, per weapon kind.
    float bare_hands = 0.0F;
    float one_handed = 0.0F;
    float two_handed = 0.0F;
    float bow = 0.0F;
    float staff = 0.0F;
    // Seconds after an ability starts until its effect, by how it looks.
    float cast_seconds = 0.0F;
    float buff_seconds = 0.0F;

    // The share of the attack time for a weapon style (empty: bare hands).
    [[nodiscard]] float fraction(std::optional<WeaponStyle> style) const;
    // Ticks from the start of an attack of `style` lasting `attack_seconds` to its hit.
    [[nodiscard]] std::uint32_t weapon_delay_ticks(std::optional<WeaponStyle> style, float attack_seconds,
                                                   engine_api::DurationNs timestep_ns) const;
    // Ticks from the start of an ability that looks like `look` to its effect.
    [[nodiscard]] std::uint32_t ability_delay_ticks(AbilityLook look, engine_api::DurationNs timestep_ns) const;
    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, GameplayError> validate() const;
    [[nodiscard]] bool operator==(const AttackTiming&) const = default;
};

// An attack waiting for its hit time (inside an attacking module's shared state, so it is rolled back and replicated
// with it).
struct PendingHit {
    // Ticks left until the hit (it lands in the tick this is 0).
    std::uint32_t ticks_left = 0;
    // The whole delay, for the view tick and the spawn name.
    std::uint32_t delay_ticks = 0;
    float yaw = 0.0F;
    float pitch = 0.0F;
    // The attacker's view tick sent with the command (0: the present).
    double view_tick = 0.0;
    // The input tick of the command (empty outside a player's input).
    std::optional<std::uint64_t> input_tick{};
    // The player who sent it (empty in a game without a network or a server script).
    std::optional<std::uint32_t> owner{};

    // A hit `delay_ticks` after the command being run now (reads the engine's input tick and sender).
    [[nodiscard]] static PendingHit starting_now(engine_api::World& world, std::uint32_t delay_ticks, float yaw,
                                                 float pitch, double view_tick);
    // One fixed tick passes: true when the hit lands in this tick.
    [[nodiscard]] bool tick();
    // The view tick to judge the hit at: the attacker's view moved on by the delay (the present stays the present).
    [[nodiscard]] double hit_view_tick() const;

    static void net_fields(auto& self, auto&& field) {
        field("ticks_left", self.ticks_left);
        field("delay_ticks", self.delay_ticks);
        field("yaw", self.yaw);
        field("pitch", self.pitch);
        // Net fields have no double: the exact bits travel.
        std::uint64_t view_tick_bits = std::bit_cast<std::uint64_t>(self.view_tick);
        field("view_tick", view_tick_bits);
        if constexpr (!std::is_const_v<std::remove_reference_t<decltype(self)>>) {
            self.view_tick = std::bit_cast<double>(view_tick_bits);
        }
        field("input_tick", self.input_tick);
        field("owner", self.owner);
    }
    [[nodiscard]] bool operator==(const PendingHit&) const = default;
};

// Runs `make(world)` as if the attack's command were running at its hit time: the sender is its owner and the input
// tick is the command's input tick plus the delay, so a projectile made with spawn_predicted gets the same name on the
// attacker's client and on the server. Returns what `make` returns.
template <class Make>
auto as_hit_input(engine_api::World& world, const PendingHit& hit, Make&& make) {
    const engine_api::NetCommandSender* sender = world.try_resource<engine_api::NetCommandSender>();
    const std::optional<std::uint32_t> sender_before = sender != nullptr ? sender->client_id : std::nullopt;
    const engine_api::NetInputTick* input = world.try_resource<engine_api::NetInputTick>();
    // 0 is "outside an input".
    const std::uint64_t tick_before = input != nullptr ? input->tick : 0;
    world.init_resource<engine_api::NetCommandSender>().client_id = hit.owner;
    world.init_resource<engine_api::NetInputTick>().begin(hit.input_tick.has_value() ? *hit.input_tick + hit.delay_ticks
                                                                                     : 0);
    const auto restore = [&world, sender_before, tick_before] {
        world.resource<engine_api::NetCommandSender>().client_id = sender_before;
        world.resource<engine_api::NetInputTick>().begin(tick_before);
    };
    if constexpr (std::is_void_v<std::invoke_result_t<Make, engine_api::World&>>) {
        std::forward<Make>(make)(world);
        restore();
    } else {
        auto made = std::forward<Make>(make)(world);
        restore();
        return made;
    }
}

}  // namespace retreat::gameplay_api
