// Crawler combat (port of `combat.rs`): who fights whom, hits, death, blocking, pushed motion and the stamina and mana
// pools. Unlike the arena's DamageRequested (players by id), a crawler hit names an **entity**, because monsters are
// not players.
//
//   CombatFaction (shared)                 spawning modules (crawler_health, monsters)   everyone who hits
//   HitRequested (message, gameplay.act)   melee, ranged, abilities, monsters            crawler_health
//   HitApplied, CombatantDied (damage set) crawler_health                                monsters, rewards, sounds
//   Guard (shared)                         melee (a raised shield)                       crawler_health
//   ForcedMotion (shared)                  abilities (dash), later knockback             character movement
//   Vitals (shared)                        vitals; spenders use try_spend_*              movement, weapons, abilities
//
// Hits are judged only on the authoritative machine; Entity values in messages are valid only in the tick they are
// written (messages are never stored).
#pragma once

#include <cstdint>
#include <optional>

#include "retreat_engine_api/entity.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::gameplay_api {

// Which side a combatant is on (a component). Make one with player() or monster().
struct CombatFaction {
    enum class Kind : std::uint8_t { Player, Monster };

    Kind kind = Kind::Player;

    [[nodiscard]] static CombatFaction player() {
        return CombatFaction{.kind = Kind::Player};
    }
    [[nodiscard]] static CombatFaction monster() {
        return CombatFaction{.kind = Kind::Monster};
    }
    static constexpr engine_api::NetStateInfo net{.id = "gameplay.faction"};
    static void net_fields(auto& self, auto&& field) {
        field("kind", self.kind);
    }
    [[nodiscard]] bool operator==(const CombatFaction&) const = default;
};

// Whether an attacker of `attacker` (empty: the world) may hurt a target of `target` standing in an area with `rules`
// (nullptr: no areas, as in a map without them). Nobody is hurt in a safe area; players hurt players only where the
// area allows PvP; monsters never hurt monsters; members of one party (`same_party`) never hurt each other. Arrival
// protection is checked beside it (Protection).
[[nodiscard]] bool can_harm(std::optional<CombatFaction> attacker, CombatFaction target, const AreaRules* rules,
                            bool same_party);

// What kind of attack a hit is (sounds, later resistances).
enum class HitKind : std::uint8_t { Melee, Ranged, Spell };

// "This attack touched `target`" (message). Only crawler_health acts on it: it checks can_harm, the target's Guard and
// life, then applies it.
struct HitRequested {
    engine_api::Entity target{};
    // The attacker's entity (empty: the world).
    std::optional<engine_api::Entity> attacker{};
    // Hit points, already scaled by the attacker's power.
    std::uint32_t amount = 0;
    HitKind kind = HitKind::Melee;
    // Where the attack came from (a guard blocks what comes from the front).
    Vec3 from{};
};

// A hit that was judged: `amount` hit points were taken (0 when blocked) (message).
struct HitApplied {
    engine_api::Entity target{};
    std::optional<engine_api::Entity> attacker{};
    std::uint32_t amount = 0;
    HitKind kind = HitKind::Melee;
    // A raised guard stopped it.
    bool blocked = false;
    // Hit points left.
    std::uint32_t remaining = 0;
};

// A combatant lost its last hit point, once per death (message).
struct CombatantDied {
    engine_api::Entity victim{};
    CombatFaction faction{};
    // Who dealt the last hit, if anyone.
    std::optional<engine_api::Entity> killer{};
    // Where the victim was.
    Vec3 position{};
};

// A raised shield on a character (shared). While `raised`, hits from within `arc_degrees` of the way the character
// looks are blocked (see guard_blocks).
struct Guard {
    bool raised = false;
    float arc_degrees = 0.0F;
    // Stamina points one blocked hit costs; without that much stamina the hit goes through.
    std::uint32_t stamina_per_block = 0;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.guard"};
    static void net_fields(auto& self, auto&& field) {
        field("raised", self.raised);
        field("arc_degrees", self.arc_degrees);
        field("stamina_per_block", self.stamina_per_block);
    }
    [[nodiscard]] bool operator==(const Guard&) const = default;
};

// Whether a raised `guard` of a character at `position` looking along `yaw` (the LookAngles yaw) stops a hit coming
// from `from`. A hit from the same spot counts as from the front.
[[nodiscard]] bool guard_blocks(const Guard& guard, Vec3 position, float yaw, Vec3 from);

// A push that moves a character regardless of its input (shared): `velocity` for `ticks_left` more ticks. Character
// movement applies it and counts it down.
struct ForcedMotion {
    Vec3 velocity{};
    std::uint32_t ticks_left = 0;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.forced_motion"};
    static void net_fields(auto& self, auto&& field) {
        field("velocity", self.velocity);
        field("ticks_left", self.ticks_left);
    }
    [[nodiscard]] bool operator==(const ForcedMotion&) const = default;
};

// Thousandths in one point of stamina or mana: pools are whole numbers of thousandths, so every machine computes the
// same values.
inline constexpr std::uint32_t milli = 1000;

// A character's stamina (attacks, sprint, dodge) and mana (spells), on its body (shared). Kept by the `vitals` module
// (maximums from CharacterStats, regeneration); spent by the modules that act.
struct Vitals {
    // Thousandths of a point.
    std::uint32_t stamina_milli = 0;
    std::uint32_t stamina_max = 0;
    std::uint32_t mana_milli = 0;
    std::uint32_t mana_max = 0;
    // Ticks before stamina regenerates again (spending restarts it).
    std::uint32_t stamina_rest_ticks = 0;

    // Full pools.
    [[nodiscard]] static Vitals full(std::uint32_t stamina_points, std::uint32_t mana_points);
    // Whole points of stamina.
    [[nodiscard]] std::uint32_t stamina() const {
        return stamina_milli / milli;
    }
    [[nodiscard]] std::uint32_t mana() const {
        return mana_milli / milli;
    }
    // Takes `amount_milli` thousandths of stamina if there are that many; `rest_ticks` restarts the pause before
    // regeneration. Spending 0 always succeeds.
    [[nodiscard]] bool try_spend_stamina(std::uint32_t amount_milli, std::uint32_t rest_ticks);
    // Takes up to `amount_milli` thousandths (sprinting drains what is left); returns whether any was there.
    bool drain_stamina(std::uint32_t amount_milli, std::uint32_t rest_ticks);
    // Takes `amount_milli` thousandths of mana if there are that many.
    [[nodiscard]] bool try_spend_mana(std::uint32_t amount_milli);
    // New maximums: the current values keep their distance to the top (a stronger character does not start empty),
    // never below 0 or above the new top.
    void set_maximums(std::uint32_t new_stamina_max, std::uint32_t new_mana_max);

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.vitals"};
    static void net_fields(auto& self, auto&& field) {
        field("stamina_milli", self.stamina_milli);
        field("stamina_max", self.stamina_max);
        field("mana_milli", self.mana_milli);
        field("mana_max", self.mana_max);
        field("stamina_rest_ticks", self.stamina_rest_ticks);
    }
    [[nodiscard]] bool operator==(const Vitals&) const = default;
};

// Whether a character is sprinting now (shared). Written by character movement every tick (sprint held, moving,
// stamina left, not cancelled); for readers such as a HUD.
struct Sprinting {
    bool sprinting = false;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.sprinting"};
    static void net_fields(auto& self, auto&& field) {
        field("sprinting", self.sprinting);
    }
    [[nodiscard]] bool operator==(const Sprinting&) const = default;
};

// "Stop sprinting" (shared tag, a one-tick request): starting any attack or class ability cancels the sprint and the
// attack happens. Inserted by the weapon and ability modules; character movement takes it away and ends the sprint
// until the sprint button is let go and pressed again.
struct StopSprint {
    static constexpr engine_api::NetStateInfo net{.id = "gameplay.stop_sprint"};
    [[nodiscard]] bool operator==(const StopSprint&) const = default;
};

// A character slowed by its own attack (shared). Written by the weapon modules when an attack starts, counted down and
// applied by character movement: the walking speed is `speed_percent` of normal for `ticks_left` more ticks, and there
// is no sprint meanwhile.
struct AttackSlow {
    std::uint32_t ticks_left = 0;
    std::uint32_t speed_percent = 0;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.attack_slow"};
    static void net_fields(auto& self, auto&& field) {
        field("ticks_left", self.ticks_left);
        field("speed_percent", self.speed_percent);
    }
    [[nodiscard]] bool operator==(const AttackSlow&) const = default;
};

// A character reeling from a hit (shared). Written by the health module where the game is decided when a hit takes hit
// points from a player and counted down by it on every machine. While active(): no moving, steering, jumping, dodging
// or sprinting (character movement holds the body still, a dash or forced motion in progress ends), no attack, guard
// or ability may start (each module refuses it) and a raised guard drops. A hit during a stun starts it again in full.
struct HitStun {
    std::uint32_t ticks_left = 0;

    // Whether the stun still holds.
    [[nodiscard]] bool active() const {
        return ticks_left > 0;
    }
    static constexpr engine_api::NetStateInfo net{.id = "gameplay.hit_stun"};
    static void net_fields(auto& self, auto&& field) {
        field("ticks_left", self.ticks_left);
    }
    [[nodiscard]] bool operator==(const HitStun&) const = default;
};

// Whether a body with this HitStun (nullptr: none) is stunned now.
[[nodiscard]] inline bool is_stunned(const HitStun* stun) {
    return stun != nullptr && stun->active();
}

}  // namespace retreat::gameplay_api
