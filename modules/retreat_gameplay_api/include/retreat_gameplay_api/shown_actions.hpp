// What a character visibly does, so every machine can animate it (port of `shown_actions.rs`). Equipment, attacks and
// dodges are otherwise private to their owner or kept in module types other modules may not read; this is their small
// public projection.
#pragma once

#include <cstdint>
#include <optional>
#include <utility>

#include "retreat_engine_api/entity.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::gameplay_api {

// How an ability looks when it is used.
enum class AbilityLook : std::uint8_t {
    // Something thrown or struck at others (a bolt, a burst, a wide strike, a dash).
    Cast,
    // Something done to oneself (a heal, a stat buff).
    Buff
};

// On a playing character (shared, replicated to everyone who sees it; a few bytes, sent only when it changes). Each
// field has exactly one writer, named on it; readers (the character's looks) start an animation when a count rises.
// Counts only grow (wrapping); a reader keeps the last count it saw.
struct ShownActions {
    // `equipment` (where the game is decided): the main hand's weapon style, empty for bare hands.
    std::optional<WeaponStyle> main_hand{};
    // `equipment`: a shield in the off hand.
    bool shield = false;
    // `melee` and `ranged`: attacks started so far.
    std::uint32_t attacks = 0;
    // `melee` and `ranged`: the last attack's weapon style (empty: bare hands).
    std::optional<WeaponStyle> attack_style{};
    // `melee` and `ranged`: how long the last attack takes (its weapon's attack time), in thousandths of a second.
    std::uint32_t attack_millis = 0;
    // `melee`: the last attack's combo step (0 the opening one; always 0 for `ranged`).
    std::uint32_t attack_step = 0;
    // `melee`: the last attack's wind-up (to its hit) and its longest recovery, in thousandths of a second; 0 when the
    // clip plays at one rate over `attack_millis` (`ranged`). A chained step cuts the recovery short by starting the
    // next attack.
    std::uint32_t attack_windup_millis = 0;
    std::uint32_t attack_recover_millis = 0;
    // `abilities`: abilities used so far.
    std::uint32_t abilities = 0;
    // `abilities`: how the last one looks.
    AbilityLook ability = AbilityLook::Cast;
    // `character_movement`: dodges (dashes) started so far.
    std::uint32_t dodges = 0;
    // `character_movement`: the last dodge's direction relative to where the character looked (x to its right, y
    // forward; unit length or zero).
    Vec2 dodge_direction{};

    // Counts an attack of `style` that takes `seconds`.
    void count_attack(std::optional<WeaponStyle> style, float seconds);
    // Counts combo step `step` of a melee attack of `style`: its wind-up to the hit and its longest recovery (the
    // clip's part before the hit plays over the wind-up, the rest over the recovery).
    void count_combo_attack(std::optional<WeaponStyle> style, std::uint32_t step, float windup_seconds,
                            float recover_seconds);

    // 2: attack_step, attack_windup_millis, attack_recover_millis (the melee combo).
    static constexpr engine_api::NetStateInfo net{.id = "gameplay.shown_actions", .version = 2};
    static void net_fields(auto& self, auto&& field) {
        field("main_hand", self.main_hand);
        field("shield", self.shield);
        field("attacks", self.attacks);
        field("attack_style", self.attack_style);
        field("attack_millis", self.attack_millis);
        field("attack_step", self.attack_step);
        field("attack_windup_millis", self.attack_windup_millis);
        field("attack_recover_millis", self.attack_recover_millis);
        field("abilities", self.abilities);
        field("ability", self.ability);
        field("dodges", self.dodges);
        field("dodge_direction_x", self.dodge_direction.x);
        field("dodge_direction_y", self.dodge_direction.y);
    }
    [[nodiscard]] bool operator==(const ShownActions&) const = default;
};

// Changes `body`'s ShownActions with `change(ShownActions&)` (adding it at the default first), for a writer that holds
// the World (a command). `body` must be alive. Adding the component invalidates references into the World.
template <class Change>
void change_shown_actions(engine_api::World& world, engine_api::Entity body, Change&& change) {
    const auto* current = world.try_get<const ShownActions>(body);
    const bool had = current != nullptr;
    const ShownActions before = had ? *current : ShownActions{};
    ShownActions shown = before;
    std::forward<Change>(change)(shown);
    if (!had || shown != before) {
        world.add<ShownActions>(body, shown);
    }
}

}  // namespace retreat::gameplay_api
