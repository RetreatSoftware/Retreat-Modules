// `abilities.cast`, `abilities.slot` and the assertions (port of `cast.rs`).
#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <vector>

#include "internal.hpp"
#include "retreat_combat_kit/aim.hpp"
#include "retreat_combat_kit/line_text.hpp"
#include "retreat_combat_kit/strike.hpp"
#include "retreat_combat_kit/who.hpp"
#include "retreat_coresdk_math/scalar.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_engine_api/predicted_spawn.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/visual_effects.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/attack_timing.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/progression.hpp"
#include "retreat_gameplay_api/projectile.hpp"
#include "retreat_gameplay_api/shown_actions.hpp"
#include "retreat_gameplay_api/stats.hpp"
#include "retreat_gameplay_api/time.hpp"

namespace retreat::modules_abilities {

namespace {

using engine_api::CommandArgs;
using engine_api::CommandOutcome;
using engine_api::CommandResult;
using engine_api::Entity;
using engine_api::World;
using gameplay_api::Vec3;

// A strike's swing is cast with one ray per this many degrees, and one more.
constexpr float degrees_per_ray = 12.0F;

[[nodiscard]] std::uint32_t melee_power(const gameplay_api::CharacterStats& stats) {
    return stats.melee_power;
}
[[nodiscard]] std::uint32_t spell_power(const gameplay_api::CharacterStats& stats) {
    return stats.spell_power;
}

// What `vitals` lacks to pay `ability` (empty: it can pay, or there are no pools).
[[nodiscard]] const char* missing_cost(const gameplay_api::Vitals* vitals, const gameplay_api::AbilityDef& ability) {
    if (vitals == nullptr) {
        return nullptr;
    }
    if (vitals->mana_milli < ability.mana * gameplay_api::milli) {
        return "not enough mana";
    }
    if (vitals->stamina_milli < ability.stamina * gameplay_api::milli) {
        return "not enough stamina";
    }
    return nullptr;
}

// How an ability's effect looks on its caster: done to oneself (a heal, a buff) or at others.
[[nodiscard]] gameplay_api::AbilityLook ability_look(const gameplay_api::AbilityEffect& effect) {
    using Kind = gameplay_api::AbilityEffect::Kind;
    return effect.kind == Kind::Heal || effect.kind == Kind::Buff ? gameplay_api::AbilityLook::Buff
                                                                  : gameplay_api::AbilityLook::Cast;
}

// One cast's caster and aim.
struct Effect {
    Entity body{};
    std::uint32_t player = 0;
    std::string name;
    Vec3 center{};
    Vec3 direction{};
    float yaw = 0.0F;
    std::uint32_t casts = 0;
    double view_tick = 0.0;

    // A glow where the ability works, once per cast on every machine that runs it.
    void flash(World& world, Vec3 at, float radius) const {
        world.resource<engine_api::VisualEffects>().play(
            engine_api::VisualEffect{.id = std::format("ability/{}/{}", name, casts),
                                     .position = at,
                                     .radius = radius,
                                     .color = {0.6F, 0.75F, 1.0F},
                                     .glow = 1.5F,
                                     .ticks = 8,
                                     .time = engine_api::EffectTime::Present});
    }

    // The living combatants the caster may hurt within `radius` of it, in name order.
    [[nodiscard]] std::vector<Entity> combatants_within(World& world, float radius) const {
        std::vector<Entity> near;
        world.for_each_named_in_name_order<const gameplay_api::CombatFaction, const engine_api::Transform>(
            [&](Entity entity, const gameplay_api::CombatFaction&, const engine_api::Transform& transform) {
                if (entity != body && !world.has<engine_api::RetiredEntity>(entity) &&
                    coresdk_math::length(transform.translation - center) <= radius) {
                    near.push_back(entity);
                }
            });
        std::erase_if(near, [&](Entity entity) { return !combat_kit::may_harm(world, body, entity); });
        return near;
    }

    void apply(World& world, const gameplay_api::AbilityDef& ability, const AbilitiesConfig& config) const {
        using Kind = gameplay_api::AbilityEffect::Kind;
        const gameplay_api::AbilityEffect& effect = ability.effect;
        const bool deciding = !world.resource<const engine_api::NetLocalClient>().client_id.has_value();
        const engine_api::DurationNs timestep = world.resource<const engine_api::FixedTime>().timestep_ns();
        switch (effect.kind) {
            case Kind::Strike: {
                flash(world, center + direction * effect.reach * 0.7F, 0.35F);
                if (deciding) {
                    const std::uint32_t power = combat_kit::power_of(world, body, &melee_power);
                    const std::int32_t rays =
                        coresdk_math::to_i32_truncated(std::ceil(effect.arc_degrees / degrees_per_ray));
                    const combat_kit::Swing swing{.attacker = body,
                                                  .origin = center,
                                                  .forward = direction,
                                                  .arc_degrees = effect.arc_degrees,
                                                  .reach = effect.reach,
                                                  .radius = config.strike_radius,
                                                  .rays = static_cast<std::uint32_t>(std::max(rays, 0)) + 1U,
                                                  .damage = gameplay_api::scaled_damage(effect.damage, power),
                                                  .kind = gameplay_api::HitKind::Melee};
                    combat_kit::swing_hits(world, swing, view_tick);
                }
                break;
            }
            case Kind::Burst: {
                flash(world, center, effect.radius);
                if (deciding) {
                    const std::uint32_t power = combat_kit::power_of(world, body, &spell_power);
                    for (const Entity target : combatants_within(world, effect.radius)) {
                        gameplay_api::write_message(
                            world,
                            gameplay_api::HitRequested{.target = target,
                                                       .attacker = body,
                                                       .amount = gameplay_api::scaled_damage(effect.damage, power),
                                                       .kind = gameplay_api::HitKind::Spell,
                                                       .from = center});
                    }
                }
                break;
            }
            case Kind::Bolt: {
                const std::uint32_t power = combat_kit::power_of(world, body, &spell_power);
                gameplay_api::Projectile projectile;
                projectile.source = gameplay_api::ProjectileSource::Ability;
                projectile.look = gameplay_api::ProjectileLook::Bolt;
                projectile.shooter = name;
                projectile.player = gameplay_api::PlayerId{.value = player};
                projectile.velocity = direction * effect.speed;
                projectile.radius = effect.radius;
                projectile.damage = gameplay_api::scaled_damage(effect.damage, power);
                projectile.kind = gameplay_api::HitKind::Spell;
                projectile.range_left = effect.range;
                projectile.ended = 0;
                const Entity bolt = engine_api::spawn_predicted(world, "spell");
                world.add<gameplay_api::Projectile>(bolt, projectile);
                world.add<engine_api::NetPose>(
                    bolt, engine_api::NetPose{.translation = center + Vec3{0.0F, cast_height, 0.0F}});
                break;
            }
            case Kind::Heal: {
                const std::uint32_t power = combat_kit::power_of(world, body, &spell_power);
                if (const auto* current = world.try_get<const gameplay_api::Health>(body)) {
                    gameplay_api::Health health = *current;
                    static_cast<void>(health.heal(gameplay_api::scaled_damage(effect.heal_amount, power)));
                    world.add<gameplay_api::Health>(body, health);
                }
                flash(world, center + Vec3{0.0F, 0.9F, 0.0F}, 0.3F);
                break;
            }
            case Kind::Buff: {
                gameplay_api::ActiveBuffs buffs;
                if (const auto* current = world.try_get<const gameplay_api::ActiveBuffs>(body)) {
                    buffs = *current;
                }
                std::erase_if(buffs.buffs, [&](const gameplay_api::Buff& buff) { return buff.ability == ability.id; });
                buffs.buffs.push_back(gameplay_api::Buff{
                    .ability = ability.id,
                    .stat = effect.stat,
                    .amount = effect.amount,
                    .ticks_left = std::max(gameplay_api::ticks_from_seconds(effect.seconds, timestep), 1U)});
                std::ranges::stable_sort(buffs.buffs, {}, &gameplay_api::Buff::ability);
                world.add<gameplay_api::ActiveBuffs>(body, buffs);
                flash(world, center + Vec3{0.0F, 0.9F, 0.0F}, 0.3F);
                break;
            }
            case Kind::Dash: {
                const gameplay_api::GroundAxes axes = gameplay_api::horizontal_axes(yaw);
                world.add<gameplay_api::ForcedMotion>(
                    body, gameplay_api::ForcedMotion{
                              .velocity = axes.forward * effect.speed,
                              .ticks_left = std::max(gameplay_api::ticks_from_seconds(effect.seconds, timestep), 1U)});
                break;
            }
        }
    }
};

// The pending ability of `body` takes effect now, from where the caster stands along the aim it sent (lag compensation
// from its view moved on by the delay; a bolt under the command's input plus the delay, so client and server name it
// alike).
void cast_effect(World& world, Entity body) {
    auto* pending = world.try_get<PendingCast>(body);
    if (pending == nullptr || !pending->pending.has_value()) {
        return;
    }
    const CastWaiting waiting = *pending->pending;
    pending->pending.reset();
    const auto* ability = world.resource<const gameplay_api::AbilityCatalog>().ability(waiting.ability);
    if (ability == nullptr) {
        return;
    }
    const gameplay_api::AbilityDef ability_copy = *ability;
    const AbilitiesConfig config = world.resource<const AbilitiesConfig>();
    const gameplay_api::PendingHit hit = waiting.hit;
    const auto* player = world.try_get<const gameplay_api::PlayerId>(body);
    const auto name = world.name_of(body);
    const auto* transform = world.try_get<const engine_api::Transform>(body);
    const Effect effect{
        .body = body,
        .player = player != nullptr ? player->value : 0U,
        .name = name ? std::string(*name) : std::string(),
        .center = transform != nullptr ? transform->translation : Vec3{},
        .direction = gameplay_api::view_direction(gameplay_api::LookAngles{.yaw = hit.yaw, .pitch = hit.pitch}),
        .yaw = hit.yaw,
        .casts = waiting.casts,
        .view_tick = hit.hit_view_tick()};
    gameplay_api::as_hit_input(world, hit, [&](World& inner) { effect.apply(inner, ability_copy, config); });
}

// The cast itself, for `abilities.cast` and for `abilities.slot` without a network. `args` only names the failures.
CommandResult cast_ability(World& world, const CommandArgs& args, const std::string& id, float yaw, float pitch,
                           double view_tick) {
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
        return gameplay_api::refused(world, args, "the dead cast nothing");
    }
    if (combat_kit::is_hit_stunned(world, body)) {
        return gameplay_api::refused(world, args, "reeling from a hit");
    }
    const auto* known = world.try_get<const gameplay_api::KnownAbilities>(body);
    if (known == nullptr || std::ranges::find(known->abilities, id) == known->abilities.end()) {
        return gameplay_api::refused(world, args, std::format("the character does not know `{}`", id));
    }
    const auto* found = world.resource<const gameplay_api::AbilityCatalog>().ability(id);
    if (found == nullptr) {
        return gameplay_api::refused(world, args, std::format("there is no ability `{}` in the data", id));
    }
    const gameplay_api::AbilityDef ability = *found;
    const auto* current = world.try_get<const gameplay_api::AbilityCooldowns>(body);
    if (current == nullptr) {
        return gameplay_api::refused(world, args, "the character has no ability state yet");
    }
    gameplay_api::AbilityCooldowns state = *current;
    if (state.cooldown(id) > 0) {
        return gameplay_api::refused(world, args, std::format("{} is not ready", ability.name));
    }
    if (const char* why = missing_cost(world.try_get<const gameplay_api::Vitals>(body), ability)) {
        return gameplay_api::refused(world, args, why);
    }
    const AbilitiesConfig config = world.resource<const AbilitiesConfig>();
    const engine_api::DurationNs timestep = world.resource<const engine_api::FixedTime>().timestep_ns();
    if (const auto* vitals = world.try_get<const gameplay_api::Vitals>(body)) {
        gameplay_api::Vitals next = *vitals;
        const std::uint32_t rest = gameplay_api::ticks_from_seconds(config.stamina_rest_seconds, timestep);
        static_cast<void>(next.try_spend_mana(ability.mana * gameplay_api::milli));
        static_cast<void>(next.try_spend_stamina(ability.stamina * gameplay_api::milli, rest));
        world.add<gameplay_api::Vitals>(body, next);
    }
    state.start(id, gameplay_api::ticks_from_seconds(ability.cooldown_seconds, timestep));
    ++state.casts;
    // Decided with the user 2026-11-28: an ability cancels the sprint and happens.
    world.add<gameplay_api::AbilityCooldowns>(body, state);
    world.add<gameplay_api::StopSprint>(body);
    const gameplay_api::AbilityLook look = ability_look(ability.effect);
    gameplay_api::change_shown_actions(world, body, [look](gameplay_api::ShownActions& shown) {
        ++shown.abilities;
        shown.ability = look;
    });
    // Ends an arrival protection at once (entry portals, crawler phase 4).
    gameplay_api::write_message(world, gameplay_api::AttackStarted{.attacker = body});
    const std::uint32_t delay = world.resource<const gameplay_api::AttackTiming>().ability_delay_ticks(look, timestep);
    const gameplay_api::PendingHit hit = gameplay_api::PendingHit::starting_now(world, delay, yaw, pitch, view_tick);
    world.add<PendingCast>(body, PendingCast{.pending = CastWaiting{.hit = hit, .ability = id, .casts = state.casts}});
    // Without a hit time (the default game data) the effect happens at once, as it always did.
    if (delay == 0) {
        cast_effect(world, body);
    }
    return CommandOutcome::proceed();
}

[[nodiscard]] std::expected<Entity, engine_api::CommandError> entity_of(World& world, const CommandArgs& args) {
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

}  // namespace

// `abilities.cast <ability> <yaw> <pitch> [view_tick]`.
CommandResult cast_command(World& world, const CommandArgs& args) {
    const bool has_view = !args.rest(3).empty();
    if (const auto count = args.expect_count(has_view ? 4 : 3); !count) {
        return std::unexpected(count.error());
    }
    const auto id = args.parse<std::string>(0, "ability");
    const auto yaw = args.parse<float>(1, "yaw");
    const auto pitch = args.parse<float>(2, "pitch");
    if (!id || !yaw || !pitch) {
        return std::unexpected(!id ? id.error() : (!yaw ? yaw.error() : pitch.error()));
    }
    double view_tick = 0.0;
    if (has_view) {
        const auto parsed = args.parse<double>(3, "view_tick");
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        view_tick = *parsed;
    }
    if (!(std::isfinite(*yaw) && std::isfinite(*pitch) && std::isfinite(view_tick))) {
        return std::unexpected(args.failure("the numbers must be finite"));
    }
    return cast_ability(world, args, *id, *yaw, *pitch, view_tick);
}

// Each tick: pending abilities count down and take effect at their time; one whose caster died meanwhile is cancelled
// (no effect, the cost and cooldown stay spent).
void cast_pending_effects(World& world) {
    std::vector<Entity> pending;
    world.for_each_named_in_name_order<const PendingCast>([&](Entity entity, const PendingCast& cast) {
        if (!world.has<engine_api::RetiredEntity>(entity) && cast.pending.has_value()) {
            pending.push_back(entity);
        }
    });
    for (const Entity body : pending) {
        if (!combat_kit::is_alive(world, body)) {
            world.add<PendingCast>(body);
            continue;
        }
        PendingCast cast = world.get<const PendingCast>(body);
        const bool due = cast.pending.has_value() && cast.pending->hit.tick();
        world.add<PendingCast>(body, cast);
        if (due) {
            cast_effect(world, body);
        }
    }
}

// An ability still waiting for its time is lost when its owner takes damage (the contract's attack timing rules). Runs
// after the damage of the tick.
void cancel_casts_of_the_hurt(World& world) {
    for (const gameplay_api::HitApplied& hit : gameplay_api::read_messages<gameplay_api::HitApplied>(world)) {
        if (hit.amount == 0) {
            continue;
        }
        auto* state = world.try_get<PendingCast>(hit.target);
        if (state != nullptr && !world.has<engine_api::RetiredEntity>(hit.target) && state->pending.has_value()) {
            state->pending.reset();
        }
    }
}

// `abilities.slot <1-4>`: this machine's character casts its n-th known ability where it aims.
CommandResult slot_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto slot = args.parse<std::uint32_t>(0, "slot (1 to 4)");
    if (!slot) {
        return std::unexpected(slot.error());
    }
    if (*slot < 1 || *slot > ability_slots) {
        return std::unexpected(args.failure("give a slot from 1 to 4"));
    }
    // Nothing starts while dead or reeling from a hit (contract HitStun).
    const auto body = combat_kit::local_body(world);
    if (!body || !combat_kit::is_alive(world, *body) || combat_kit::is_hit_stunned(world, *body)) {
        return CommandOutcome::proceed();
    }
    const auto* known = world.try_get<const gameplay_api::KnownAbilities>(*body);
    if (known == nullptr || known->abilities.size() < *slot) {
        return CommandOutcome::proceed();
    }
    const std::string id = known->abilities[*slot - 1];
    float reach = 20.0F;
    if (const auto* ability = world.resource<const gameplay_api::AbilityCatalog>().ability(id)) {
        using Kind = gameplay_api::AbilityEffect::Kind;
        if (ability->effect.kind == Kind::Bolt) {
            reach = ability->effect.range;
        } else if (ability->effect.kind == Kind::Strike) {
            reach = ability->effect.reach;
        }
    }
    const auto* transform = world.try_get<const engine_api::Transform>(*body);
    const Vec3 center = transform != nullptr ? transform->translation : Vec3{};
    const double view_tick = combat_kit::view_tick_for(world, *body);
    const auto aim = combat_kit::aim_from_view(world, *body, center + Vec3{0.0F, cast_height, 0.0F}, reach, view_tick);
    if (!aim) {
        return CommandOutcome::proceed();
    }
    if (world.resource<const engine_api::NetInputQueue>().accepting) {
        world.resource<engine_api::NetInputQueue>().push(
            std::format("abilities.cast {} {} {} {}", id, engine_api::display_number(aim->yaw),
                        engine_api::display_number(aim->pitch), combat_kit::view_tick_text(view_tick)));
        return CommandOutcome::proceed();
    }
    // Without a network this machine decides: cast here (a handler cannot run another command line, so the cast is
    // called directly with the same arguments).
    const CommandArgs cast_args("abilities.cast", "abilities.cast <ability> <yaw> <pitch> [view_tick]",
                                {id, engine_api::display_number(aim->yaw), engine_api::display_number(aim->pitch),
                                 combat_kit::view_tick_text(view_tick)});
    return cast_command(world, cast_args);
}

// `assert.ability_casts <entity> <count>`.
CommandResult assert_casts_command(World& world, const CommandArgs& args) {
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
    const auto* state = world.try_get<const gameplay_api::AbilityCooldowns>(*body);
    const std::uint32_t casts = state != nullptr ? state->casts : 0;
    if (casts != *expected) {
        return std::unexpected(args.failure(std::format("it cast {} times, expected {}", casts, *expected)));
    }
    return CommandOutcome::proceed();
}

// `assert.buff <entity> <stat> <amount>`: what its buffs add to the stat.
CommandResult assert_buff_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(3); !count) {
        return std::unexpected(count.error());
    }
    const auto stat_id = args.parse<std::string>(1, "stat");
    const auto expected = args.parse<std::int32_t>(2, "amount");
    if (!stat_id || !expected) {
        return std::unexpected(!stat_id ? stat_id.error() : expected.error());
    }
    const auto stat = gameplay_api::stat_from_id(*stat_id);
    if (!stat) {
        return std::unexpected(args.failure("the stat is one of strength, agility, intelligence, vitality"));
    }
    const auto body = entity_of(world, args);
    if (!body) {
        return std::unexpected(body.error());
    }
    const auto* buffs = world.try_get<const gameplay_api::ActiveBuffs>(*body);
    const std::int32_t actual = buffs != nullptr ? buffs->stats().get(*stat) : 0;
    if (actual != *expected) {
        return std::unexpected(
            args.failure(std::format("its buffs add {} {}, expected {}", actual, *stat_id, *expected)));
    }
    return CommandOutcome::proceed();
}

}  // namespace retreat::modules_abilities
