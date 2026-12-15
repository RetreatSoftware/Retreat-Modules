// `ranged.shoot`, the shot's release and the assertions (port of `commands.rs`).
#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <vector>

#include "internal.hpp"
#include "retreat_combat_kit/who.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/predicted_spawn.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/attack_timing.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/projectile.hpp"
#include "retreat_gameplay_api/shown_actions.hpp"
#include "retreat_gameplay_api/stats.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_ranged/config.hpp"

namespace retreat::modules_ranged {

namespace {

using engine_api::CommandArgs;
using engine_api::CommandOutcome;
using engine_api::CommandResult;
using engine_api::Entity;
using engine_api::World;

// Whether `vitals` has what one shot of `profile` costs (stamina for a bow, mana for a staff).
[[nodiscard]] bool can_pay(const gameplay_api::Vitals* vitals, const gameplay_api::WeaponProfile& profile) {
    if (vitals == nullptr) {
        return true;
    }
    const std::uint32_t cost = profile.cost * gameplay_api::milli;
    return profile.style == gameplay_api::WeaponStyle::Staff ? vitals->mana_milli >= cost
                                                             : vitals->stamina_milli >= cost;
}

[[nodiscard]] std::uint32_t spell_power(const gameplay_api::CharacterStats& stats) {
    return stats.spell_power;
}
[[nodiscard]] std::uint32_t ranged_power(const gameplay_api::CharacterStats& stats) {
    return stats.ranged_power;
}

// The pending shot of `body` leaves now: an arrow or bolt from where the shooter stands along the aim it sent, made
// with spawn_predicted under the command's input moved on by the delay (the same name on the shooter's client and the
// server); the shot counts (and is heard) now.
void release_shot(World& world, Entity body) {
    auto* current = world.try_get<RangedState>(body);
    if (current == nullptr || !current->pending.has_value()) {
        return;
    }
    RangedState state = *current;
    const gameplay_api::PendingHit hit = *state.pending;
    state.pending.reset();
    const bool staff = state.pending_staff;
    ++state.shots;
    if (staff) {
        ++state.bolts;
    }
    world.add<RangedState>(body, state);
    const RangedConfig config = world.resource<const RangedConfig>();
    const std::uint32_t power = combat_kit::power_of(world, body, staff ? &spell_power : &ranged_power);
    const auto* transform = world.try_get<const engine_api::Transform>(body);
    const gameplay_api::Vec3 center = transform != nullptr ? transform->translation : gameplay_api::Vec3{};
    const auto name = world.name_of(body);
    const auto* player = world.try_get<const gameplay_api::PlayerId>(body);
    const gameplay_api::Vec3 direction =
        gameplay_api::view_direction(gameplay_api::LookAngles{.yaw = hit.yaw, .pitch = hit.pitch});
    gameplay_api::Projectile projectile;
    projectile.source = gameplay_api::ProjectileSource::Ranged;
    projectile.look = staff ? gameplay_api::ProjectileLook::Bolt : gameplay_api::ProjectileLook::Arrow;
    projectile.shooter = name ? std::string(*name) : std::string();
    if (player != nullptr) {
        projectile.player = *player;
    }
    projectile.velocity = direction * (staff ? config.bolt_speed : config.arrow_speed);
    projectile.radius = staff ? config.bolt_radius : config.arrow_radius;
    projectile.damage = gameplay_api::scaled_damage(state.pending_damage, power);
    projectile.kind = staff ? gameplay_api::HitKind::Spell : gameplay_api::HitKind::Ranged;
    projectile.range_left = state.pending_reach;
    projectile.ended = 0;
    gameplay_api::as_hit_input(world, hit, [&](World& inner) {
        const Entity entity = engine_api::spawn_predicted(inner, staff ? "bolt" : "arrow");
        inner.add<gameplay_api::Projectile>(entity, projectile);
        inner.add<engine_api::NetPose>(
            entity, engine_api::NetPose{.translation = center + gameplay_api::Vec3{0.0F, shot_height, 0.0F}});
    });
}

}  // namespace

std::optional<std::pair<std::string, gameplay_api::WeaponProfile>> ranged_weapon(World& world, Entity body) {
    const auto wielded = gameplay_api::wielded_weapon(world, body);
    if (!wielded.has_value() || gameplay_api::is_melee(wielded->profile.style)) {
        return std::nullopt;
    }
    const auto* base = world.resource<const gameplay_api::GridItemCatalog>().base(wielded->item.base);
    return std::pair{base != nullptr ? base->name : wielded->item.base, wielded->profile};
}

// `ranged.shoot <yaw> <pitch>`.
CommandResult shoot_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto yaw = args.parse<float>(0, "yaw");
    const auto pitch = args.parse<float>(1, "pitch");
    if (!yaw || !pitch) {
        return std::unexpected(!yaw ? yaw.error() : pitch.error());
    }
    if (!(std::isfinite(*yaw) && std::isfinite(*pitch))) {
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
        return gameplay_api::refused(world, args, "the dead do not shoot");
    }
    if (combat_kit::is_hit_stunned(world, body)) {
        return gameplay_api::refused(world, args, "reeling from a hit");
    }
    const auto weapon = ranged_weapon(world, body);
    if (!weapon) {
        return gameplay_api::refused(world, args, "the main hand holds no bow or staff");
    }
    const gameplay_api::WeaponProfile& profile = weapon->second;
    const auto* current = world.try_get<const RangedState>(body);
    if (current == nullptr) {
        return gameplay_api::refused(world, args, "the character has no ranged state yet");
    }
    RangedState state = *current;
    if (state.cooldown_ticks > 0) {
        return gameplay_api::refused(world, args, "the weapon is not ready");
    }
    const RangedConfig config = world.resource<const RangedConfig>();
    const engine_api::DurationNs timestep = world.resource<const engine_api::FixedTime>().timestep_ns();
    if (const auto* vitals = world.try_get<const gameplay_api::Vitals>(body)) {
        if (!can_pay(vitals, profile)) {
            return gameplay_api::refused(world, args, "not enough stamina or mana");
        }
        gameplay_api::Vitals next = *vitals;
        if (profile.style == gameplay_api::WeaponStyle::Staff) {
            static_cast<void>(next.try_spend_mana(profile.cost * gameplay_api::milli));
        } else {
            static_cast<void>(
                next.try_spend_stamina(profile.cost * gameplay_api::milli,
                                       gameplay_api::ticks_from_seconds(config.stamina_rest_seconds, timestep)));
        }
        world.add<gameplay_api::Vitals>(body, next);
    }
    state.cooldown_ticks = std::max(gameplay_api::ticks_from_seconds(profile.attack_seconds, timestep), 1U);
    const std::uint32_t delay = world.resource<const gameplay_api::AttackTiming>().weapon_delay_ticks(
        profile.style, profile.attack_seconds, timestep);
    state.pending = gameplay_api::PendingHit::starting_now(world, delay, *yaw, *pitch, 0.0);
    state.pending_staff = profile.style == gameplay_api::WeaponStyle::Staff;
    state.pending_damage = profile.damage;
    state.pending_reach = profile.reach;
    world.add<RangedState>(body, state);
    world.add<gameplay_api::AttackSlow>(body, gameplay_api::AttackSlow{.ticks_left = gameplay_api::ticks_from_seconds(
                                                                           config.draw_slow_seconds, timestep),
                                                                       .speed_percent = config.draw_slow_percent});
    world.add<gameplay_api::StopSprint>(body);
    gameplay_api::change_shown_actions(world, body, [&](gameplay_api::ShownActions& shown) {
        shown.count_attack(profile.style, profile.attack_seconds);
    });
    // Ends an arrival protection at once (entry portals, crawler phase 4).
    gameplay_api::write_message(world, gameplay_api::AttackStarted{.attacker = body});
    // Without a release time (the default game data) the shot leaves at once, as it always did.
    if (delay == 0) {
        release_shot(world, body);
    }
    return CommandOutcome::proceed();
}

// Each tick: pending shots count down and leave at their release time; one whose shooter died meanwhile is cancelled
// (nothing leaves, the cost stays spent).
void release_pending_shots(World& world) {
    std::vector<Entity> pending;
    world.for_each_named_in_name_order<const RangedState>([&](Entity entity, const RangedState& state) {
        if (!world.has<engine_api::RetiredEntity>(entity) && state.pending.has_value()) {
            pending.push_back(entity);
        }
    });
    for (const Entity body : pending) {
        RangedState state = world.get<const RangedState>(body);
        if (!combat_kit::is_alive(world, body)) {
            state.pending.reset();
            world.add<RangedState>(body, state);
            continue;
        }
        const bool due = state.pending.has_value() && state.pending->tick();
        world.add<RangedState>(body, state);
        if (due) {
            release_shot(world, body);
        }
    }
}

// A shot still waiting for its time is lost when its owner takes damage (the contract's attack timing rules). Runs
// after the damage of the tick.
void cancel_shots_of_the_hurt(World& world) {
    for (const gameplay_api::HitApplied& hit : gameplay_api::read_messages<gameplay_api::HitApplied>(world)) {
        if (hit.amount == 0) {
            continue;
        }
        auto* state =
            world.has<engine_api::RetiredEntity>(hit.target) ? nullptr : world.try_get<RangedState>(hit.target);
        if (state != nullptr && state->pending.has_value()) {
            state->pending.reset();
        }
    }
}

// `assert.ranged_shots <entity> <count>`.
CommandResult assert_shots_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto name = args.parse<std::string>(0, "entity");
    const auto expected = args.parse<std::uint32_t>(1, "count");
    if (!name || !expected) {
        return std::unexpected(!name ? name.error() : expected.error());
    }
    const auto body = combat_kit::named(world, *name);
    if (!body) {
        return std::unexpected(args.failure(std::format("there is no entity `{}`", *name)));
    }
    const auto* state = world.try_get<const RangedState>(*body);
    const std::uint32_t shots = state != nullptr ? state->shots : 0;
    if (shots != *expected) {
        return std::unexpected(args.failure(std::format("it shot {} times, expected {}", shots, *expected)));
    }
    return CommandOutcome::proceed();
}

// `assert.projectiles <count>`: this module's projectiles still flying.
CommandResult assert_projectiles_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::uint32_t>(0, "count");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    std::size_t flying = 0;
    world.for_each_named_in_name_order<const gameplay_api::Projectile>(
        [&](Entity entity, const gameplay_api::Projectile& projectile) {
            if (!world.has<engine_api::RetiredEntity>(entity) &&
                projectile.source == gameplay_api::ProjectileSource::Ranged && projectile.ended == 0) {
                ++flying;
            }
        });
    if (flying != *expected) {
        return std::unexpected(args.failure(std::format("{} are flying, expected {}", flying, *expected)));
    }
    return CommandOutcome::proceed();
}

}  // namespace retreat::modules_ranged
