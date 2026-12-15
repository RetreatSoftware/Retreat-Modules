// `melee.*` and its assertions (port of `commands.rs`). Clients may send `melee.swing` and `melee.guard`.
#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <vector>

#include "internal.hpp"
#include "retreat_combat_kit/strike.hpp"
#include "retreat_combat_kit/who.hpp"
#include "retreat_coresdk_math/scalar.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/attack_timing.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/shown_actions.hpp"
#include "retreat_gameplay_api/stats.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_melee/combo.hpp"
#include "retreat_module_melee/config.hpp"

namespace retreat::modules_melee {

namespace {

using engine_api::CommandArgs;
using engine_api::CommandError;
using engine_api::CommandOutcome;
using engine_api::CommandResult;
using engine_api::Entity;
using engine_api::World;

// A melee swing's arc is cast with one ray per this many degrees, and one more.
constexpr float degrees_per_ray = 12.0F;

[[nodiscard]] std::expected<Entity, CommandError> entity_of(World& world, const CommandArgs& args) {
    const auto name = args.parse<std::string>(0, "entity");
    if (!name) {
        return std::unexpected(name.error());
    }
    const auto found = combat_kit::named(world, *name);
    if (!found) {
        return std::unexpected(args.failure(std::format("there is no entity `{}`", *name)));
    }
    return *found;
}

[[nodiscard]] MeleeState state_of(World& world, Entity body) {
    const auto* state = world.try_get<const MeleeState>(body);
    return state != nullptr ? *state : MeleeState{};
}

// Cancels the pending swing and ends the combo of `body`, freeing it to move. The caller writes `state` back.
void end_combo(World& world, Entity body, MeleeState& state) {
    state.pending.reset();
    if (state.combo.has_value()) {
        state.combo.reset();
        world.remove<gameplay_api::AttackSlow>(body);
    }
}

// The pending swing of `body` lands now from where it stands, along the aim sent with the command; where the game is
// decided, the hits (lag-compensated from the attacker's view moved on by the delay).
void land_swing(World& world, Entity body) {
    auto* current = world.try_get<MeleeState>(body);
    if (current == nullptr) {
        return;
    }
    MeleeState state = *current;
    if (!state.pending.has_value()) {
        return;
    }
    const gameplay_api::PendingHit hit = *state.pending;
    state.pending.reset();
    const MeleeConfig config = world.resource<const MeleeConfig>();
    const auto* transform = world.try_get<const engine_api::Transform>(body);
    const gameplay_api::Vec3 center = transform != nullptr ? transform->translation : gameplay_api::Vec3{};
    state.last_origin = center;
    ++state.landed;
    world.add<MeleeState>(body, state);
    // A client only predicts the swing: hits are the server's to judge.
    if (!world.resource<const engine_api::NetLocalClient>().client_id.has_value()) {
        const std::uint32_t power = combat_kit::power_of(
            world, body, [](const gameplay_api::CharacterStats& stats) { return stats.melee_power; });
        const std::int32_t arc_rays =
            coresdk_math::to_i32_truncated(std::ceil(state.last_arc_degrees / degrees_per_ray));
        const combat_kit::Swing swing{.attacker = body,
                                      .origin = center,
                                      .forward = state.last_direction,
                                      .arc_degrees = state.last_arc_degrees,
                                      .reach = state.last_reach,
                                      .radius = config.swing_radius,
                                      .rays = static_cast<std::uint32_t>(std::max(arc_rays, 0)) + 1U,
                                      .damage = gameplay_api::scaled_damage(state.pending_damage, power),
                                      .kind = gameplay_api::HitKind::Melee};
        combat_kit::swing_hits(world, swing, hit.hit_view_tick());
    }
}

}  // namespace

std::optional<MeleeWeapon> melee_weapon(World& world, Entity body) {
    const auto wielded = gameplay_api::wielded_weapon(world, body);
    if (wielded.has_value()) {
        if (!gameplay_api::is_melee(wielded->profile.style)) {
            return std::nullopt;
        }
        const auto* base = world.resource<const gameplay_api::GridItemCatalog>().base(wielded->item.base);
        return MeleeWeapon{.name = base != nullptr ? base->name : wielded->item.base, .profile = wielded->profile};
    }
    return MeleeWeapon{.name = "Bare hands", .profile = world.resource<const MeleeConfig>().fists};
}

// `melee.swing <yaw> <pitch> [view_tick]`.
CommandResult swing_command(World& world, const CommandArgs& args) {
    const bool has_view = !args.rest(2).empty();
    if (const auto count = args.expect_count(has_view ? 3 : 2); !count) {
        return std::unexpected(count.error());
    }
    const auto yaw = args.parse<float>(0, "yaw");
    const auto pitch = args.parse<float>(1, "pitch");
    if (!yaw || !pitch) {
        return std::unexpected(!yaw ? yaw.error() : pitch.error());
    }
    double view_tick = 0.0;
    if (has_view) {
        const auto parsed = args.parse<double>(2, "view_tick");
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        view_tick = *parsed;
    }
    if (!(std::isfinite(*yaw) && std::isfinite(*pitch) && std::isfinite(view_tick))) {
        return std::unexpected(args.failure("the numbers must be finite"));
    }
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto character = gameplay_api::character_of(world, *player);
    if (!character) {
        return gameplay_api::refused(world, args, "the player has no character");
    }
    const Entity body = *character;
    if (!combat_kit::is_alive(world, body)) {
        return gameplay_api::refused(world, args, "the dead do not swing");
    }
    if (combat_kit::is_hit_stunned(world, body)) {
        return gameplay_api::refused(world, args, "reeling from a hit");
    }
    const auto* guard = world.try_get<const gameplay_api::Guard>(body);
    if (guard != nullptr && guard->raised) {
        return gameplay_api::refused(world, args, "lower the shield to swing");
    }
    const auto weapon = melee_weapon(world, body);
    if (!weapon) {
        return gameplay_api::refused(world, args, "the main hand holds no melee weapon");
    }
    // Empty: bare hands (no weapon in the main hand).
    std::optional<gameplay_api::WeaponStyle> shown_style;
    if (const auto wielded = gameplay_api::wielded_weapon(world, body)) {
        shown_style = wielded->profile.style;
    }
    const auto* current = world.try_get<const MeleeState>(body);
    if (current == nullptr) {
        return gameplay_api::refused(world, args, "the character has no melee state yet");
    }
    MeleeState state = *current;
    const auto step = next_step(state.combo);
    if (!step) {
        return gameplay_api::refused(world, args, "the weapon is not ready");
    }
    const MeleeConfig config = world.resource<const MeleeConfig>();
    const engine_api::DurationNs timestep = world.resource<const engine_api::FixedTime>().timestep_ns();
    if (const auto* vitals = world.try_get<const gameplay_api::Vitals>(body)) {
        gameplay_api::Vitals next = *vitals;
        const std::uint32_t rest = gameplay_api::ticks_from_seconds(config.stamina_rest_seconds, timestep);
        if (!next.try_spend_stamina(weapon->profile.cost * gameplay_api::milli, rest)) {
            return gameplay_api::refused(world, args, "not enough stamina");
        }
        world.add<gameplay_api::Vitals>(body, next);
    }
    const std::uint32_t steps = state.combo.has_value() ? state.combo->steps : config.combo_steps(shown_style);
    const StepTiming timing =
        step_timing(config.combo, steps, *step,
                    world.resource<const gameplay_api::AttackTiming>().weapon_delay_ticks(
                        shown_style, weapon->profile.attack_seconds, timestep),
                    std::max(gameplay_api::ticks_from_seconds(weapon->profile.attack_seconds, timestep), 1U),
                    gameplay_api::ticks_from_seconds(config.combo.window_seconds, timestep));
    const std::uint32_t delay = timing.windup;
    state.combo = ComboProgress::starting(*step, steps, timing);
    ++state.swings;
    state.last_direction = gameplay_api::view_direction(gameplay_api::LookAngles{.yaw = *yaw, .pitch = *pitch});
    state.last_arc_degrees = config.arc_of(weapon->profile.style);
    state.last_reach = weapon->profile.reach;
    state.pending = gameplay_api::PendingHit::starting_now(world, delay, *yaw, *pitch, view_tick);
    state.pending_damage = (weapon->profile.damage * timing.damage_percent + 99U) / 100U;
    world.add<MeleeState>(body, state);
    // No moving until the step ends; a chained step replaces this with its own.
    world.add<gameplay_api::AttackSlow>(body,
                                        gameplay_api::AttackSlow{.ticks_left = timing.ends_at, .speed_percent = 0});
    world.add<gameplay_api::StopSprint>(body);
    const float timestep_seconds = world.resource<const engine_api::FixedTime>().timestep_seconds();
    const auto seconds = [timestep_seconds](std::uint32_t ticks) {
        return static_cast<float>(ticks) * timestep_seconds;
    };
    gameplay_api::change_shown_actions(world, body, [&](gameplay_api::ShownActions& shown) {
        shown.count_combo_attack(shown_style, *step, seconds(timing.windup), seconds(timing.ends_at - timing.windup));
    });
    // Ends an arrival protection at once (entry portals, crawler phase 4).
    gameplay_api::write_message(world, gameplay_api::AttackStarted{.attacker = body});
    // Without a hit time (the default game data) the swing lands at once, as it always did.
    if (delay == 0) {
        land_swing(world, body);
    }
    return CommandOutcome::proceed();
}

// Each tick: pending swings count down and land at their hit time; one whose swinger died or raised the guard meanwhile
// is cancelled (no hit, the stamina stays spent).
void land_pending_swings(World& world) {
    std::vector<Entity> pending;
    world.for_each_named_in_name_order<const MeleeState>([&](Entity entity, const MeleeState& state) {
        if (!world.has<engine_api::RetiredEntity>(entity) && state.pending.has_value()) {
            pending.push_back(entity);
        }
    });
    for (const Entity body : pending) {
        const auto* guard = world.try_get<const gameplay_api::Guard>(body);
        const bool guarded = guard != nullptr && guard->raised;
        MeleeState state = state_of(world, body);
        if (!combat_kit::is_alive(world, body) || guarded) {
            end_combo(world, body, state);
            world.add<MeleeState>(body, state);
            continue;
        }
        const bool due = state.pending.has_value() && state.pending->tick();
        world.add<MeleeState>(body, state);
        if (due) {
            land_swing(world, body);
        }
    }
}

// `assert.melee_landed <entity> <count>`: swings whose hit time came.
CommandResult assert_landed_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::uint32_t>(1, "count");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto body = entity_of(world, args);
    if (!body) {
        return std::unexpected(body.error());
    }
    const std::uint32_t landed = state_of(world, *body).landed;
    if (landed != *expected) {
        return std::unexpected(args.failure(std::format("{} of its swings landed, expected {}", landed, *expected)));
    }
    return CommandOutcome::proceed();
}

// `melee.guard <0|1>`: raises the shield (with a shield in the off hand and stamina left) or lowers it.
CommandResult guard_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto raise = args.parse<std::uint8_t>(0, "0 or 1");
    if (!raise) {
        return std::unexpected(raise.error());
    }
    if (*raise > 1) {
        return std::unexpected(args.failure("give 0 (lower) or 1 (raise)"));
    }
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto character = gameplay_api::character_of(world, *player);
    if (!character) {
        return gameplay_api::refused(world, args, "the player has no character");
    }
    const Entity body = *character;
    const MeleeConfig config = world.resource<const MeleeConfig>();
    const bool raised = *raise == 1;
    if (raised) {
        if (!combat_kit::is_alive(world, body)) {
            return gameplay_api::refused(world, args, "the dead do not block");
        }
        if (combat_kit::is_hit_stunned(world, body)) {
            return gameplay_api::refused(world, args, "reeling from a hit");
        }
        if (!gameplay_api::holds_shield(world, body)) {
            return gameplay_api::refused(world, args, "there is no shield in the off hand");
        }
        const auto* vitals = world.try_get<const gameplay_api::Vitals>(body);
        if (vitals != nullptr && vitals->stamina_milli == 0) {
            return gameplay_api::refused(world, args, "not enough stamina to block");
        }
    }
    if (raised && world.has<MeleeState>(body)) {
        // Raising the guard cancels a swing still waiting for its hit time and ends the combo.
        MeleeState state = state_of(world, body);
        end_combo(world, body, state);
        world.add<MeleeState>(body, state);
    }
    world.add<gameplay_api::Guard>(body, gameplay_api::Guard{.raised = raised,
                                                             .arc_degrees = config.guard_arc_degrees,
                                                             .stamina_per_block = config.stamina_per_block});
    return CommandOutcome::proceed();
}

// `assert.melee_swings <entity> <count>`.
CommandResult assert_swings_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::uint32_t>(1, "count");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto body = entity_of(world, args);
    if (!body) {
        return std::unexpected(body.error());
    }
    const std::uint32_t swings = state_of(world, *body).swings;
    if (swings != *expected) {
        return std::unexpected(args.failure(std::format("it swung {} times, expected {}", swings, *expected)));
    }
    return CommandOutcome::proceed();
}

// `assert.guard <entity> <up|down>`.
CommandResult assert_guard_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::string>(1, "up or down");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    if (*expected != "up" && *expected != "down") {
        return std::unexpected(args.failure("give up or down"));
    }
    const auto body = entity_of(world, args);
    if (!body) {
        return std::unexpected(body.error());
    }
    const auto* guard = world.try_get<const gameplay_api::Guard>(*body);
    const bool up = guard != nullptr && guard->raised;
    if (up != (*expected == "up")) {
        return std::unexpected(args.failure(std::format("the guard is {}", up ? "up" : "down")));
    }
    return CommandOutcome::proceed();
}

// A swing still waiting for its time is lost when its owner takes damage (the contract's attack timing rules), and any
// damage ends the combo and frees the swinger to move (the hit reaction replaces the attack's animation). Runs after
// the damage of the tick.
void cancel_swings_of_the_hurt(World& world) {
    for (const gameplay_api::HitApplied& hit : gameplay_api::read_messages<gameplay_api::HitApplied>(world)) {
        if (hit.amount == 0) {
            continue;
        }
        auto* state = world.try_get<MeleeState>(hit.target);
        if (state != nullptr && !world.has<engine_api::RetiredEntity>(hit.target) &&
            (state->pending.has_value() || state->combo.has_value())) {
            state->pending.reset();
            state->combo.reset();
            world.remove<gameplay_api::AttackSlow>(hit.target);
        }
    }
}

// `assert.melee_step <entity> <step|none>`: the combo step running, counted from 1.
CommandResult assert_step_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::string>(1, "step or none");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    std::optional<std::uint32_t> want;
    if (*expected != "none") {
        const auto number = args.parse<std::uint32_t>(1, "step or none");
        if (!number || *number < 1) {
            return std::unexpected(args.failure("give a step from 1 or none"));
        }
        want = *number;
    }
    const auto body = entity_of(world, args);
    if (!body) {
        return std::unexpected(body.error());
    }
    const MeleeState state = state_of(world, *body);
    std::optional<std::uint32_t> running;
    if (state.combo.has_value()) {
        running = state.combo->step + 1;
    }
    if (running != want) {
        const std::string shown = running.has_value() ? std::format("step {}", *running) : "none";
        return std::unexpected(args.failure(std::format("the combo is at {}, expected {}", shown, *expected)));
    }
    return CommandOutcome::proceed();
}

// `assert.melee_ready <entity>`: a swing would start now (not reeling from a hit, and no step running or the running
// one's chain window is open and it is not the last). Scripts wait on it to chain at the chain point.
CommandResult assert_ready_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto body = entity_of(world, args);
    if (!body) {
        return std::unexpected(body.error());
    }
    if (combat_kit::is_hit_stunned(world, *body)) {
        return std::unexpected(args.failure("the swinger reels from a hit (contract `HitStun`)"));
    }
    const std::optional<ComboProgress> combo = state_of(world, *body).combo;
    if (!next_step(combo).has_value()) {
        // A missing combo is always ready, so `combo` is set here.
        const ComboProgress running = combo.value_or(ComboProgress{});
        return std::unexpected(args.failure(std::format(
            "the weapon is not ready: step {} of {} at tick {}, chain window {} to {}, ends at {}", running.step + 1,
            running.steps, running.elapsed, running.chain_at, running.window_end, running.ends_at)));
    }
    return CommandOutcome::proceed();
}

}  // namespace retreat::modules_melee
