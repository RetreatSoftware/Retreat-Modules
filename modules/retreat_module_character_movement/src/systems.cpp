// The per-tick systems: attach the state, this machine's input, the movement itself, respawns and sounds.
#include <format>
#include <vector>

#include "internal.hpp"
#include "retreat_coresdk_math/scalar.hpp"
#include "retreat_coresdk_math/trig.hpp"
#include "retreat_engine_api/analog_input.hpp"
#include "retreat_engine_api/character_motion.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/damage.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/shown_actions.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_character_movement/config.hpp"
#include "retreat_module_character_movement/module.hpp"
#include "retreat_module_character_movement/motion.hpp"

namespace retreat::modules_character_movement {
namespace {

namespace api = engine_api;
namespace math = coresdk_math;
using gameplay_api::LookAngles;
using gameplay_api::PlayerId;

// Every live player with movement, in name order (a snapshot: components may be added while walking it).
[[nodiscard]] std::vector<api::Entity> movers(api::World& world) {
    std::vector<api::Entity> found;
    world.for_each_named_in_name_order<const PlayerId, const MovementState>(
        [&](api::Entity entity, const PlayerId&, const MovementState&) {
            if (!world.has<api::RetiredEntity>(entity) && world.has<LookAngles>(entity)) {
                found.push_back(entity);
            }
        });
    return found;
}

void set_state(api::World& world, api::Entity entity, const MovementState& state) {
    if (state != world.get<const MovementState>(entity)) {
        world.add<MovementState>(entity, state);
    }
}

// The pools after this tick's dash and sprint, and whether the body sprints.
void spend_stamina(api::World& world, api::Entity entity, const MovementConfig& config, std::uint32_t rest,
                   std::uint32_t sprint_milli, bool dashed, bool sprinting) {
    const auto* current = world.try_get<const gameplay_api::Vitals>(entity);
    if (current != nullptr) {
        gameplay_api::Vitals pools = *current;
        if (dashed) {
            // `can_dash` checked the cost before the dash started, so this cannot fail.
            static_cast<void>(pools.try_spend_stamina(config.dash_stamina * gameplay_api::milli, rest));
        }
        if (sprinting) {
            pools.drain_stamina(sprint_milli, rest);
        }
        if (pools != *current) {
            world.add<gameplay_api::Vitals>(entity, pools);
        }
    }
    const auto* shown = world.try_get<const gameplay_api::Sprinting>(entity);
    if (shown == nullptr || shown->sprinting != sprinting) {
        world.add<gameplay_api::Sprinting>(entity, gameplay_api::Sprinting{.sprinting = sprinting});
    }
}

void move_one(api::World& world, api::Entity entity, const MovementConfig& config, api::DurationNs tick,
              std::uint32_t rest, std::uint32_t sprint_milli) {
    // Reeling from a hit: held still, a push in progress ends.
    const bool stunned = gameplay_api::is_stunned(world.try_get<const gameplay_api::HitStun>(entity));
    if (world.has<gameplay_api::StopSprint>(entity)) {
        // An attack or ability started: the sprint ends until the button is pressed again.
        MovementState cancelled = world.get<const MovementState>(entity);
        cancelled.sprint_cancelled = true;
        set_state(world, entity, cancelled);
        world.remove<gameplay_api::StopSprint>(entity);
    }
    const auto* health = world.try_get<const gameplay_api::Health>(entity);
    const bool can_act = health == nullptr || health->is_alive();
    if (auto* forced = world.try_get<gameplay_api::ForcedMotion>(entity); forced != nullptr && forced->ticks_left > 0) {
        const gameplay_api::Vec3 push = forced->velocity;
        forced->ticks_left = stunned ? 0 : forced->ticks_left - 1;
        if (can_act && !stunned) {
            world.add<api::PhysicsVelocitySet>(entity, api::PhysicsVelocitySet{.value = push});
            return;
        }
    }
    std::uint32_t speed_percent = 100;
    if (auto* slow = world.try_get<gameplay_api::AttackSlow>(entity); slow != nullptr && slow->ticks_left > 0) {
        --slow->ticks_left;
        speed_percent = slow->speed_percent;
    }
    if (stunned) {
        speed_percent = 0;
    }
    const auto* vitals = world.try_get<const gameplay_api::Vitals>(entity);
    const bool has_stamina = vitals == nullptr || vitals->stamina_milli > 0;
    const bool can_dash = vitals == nullptr || vitals->stamina_milli >= config.dash_stamina * gameplay_api::milli;
    const auto* ground = world.try_get<const api::CharacterGround>(entity);
    const float yaw = world.get<const LookAngles>(entity).yaw;
    // The engine makes a new body's velocity a tick late on some orders: it is at rest until then.
    const auto* body_velocity = world.try_get<const api::PhysicsVelocity>(entity);
    const MovementStep step{
        .velocity = body_velocity != nullptr ? body_velocity->linear : gameplay_api::Vec3{},
        .grounded = ground != nullptr && ground->grounded,
        .yaw = yaw,
        .can_act = can_act,
        .can_sprint = has_stamina,
        .can_dash = can_dash,
        .speed_percent = speed_percent,
        .tick = tick,
    };
    const MovementState before = world.get<const MovementState>(entity);
    MovementState next = before;
    const gameplay_api::Vec3 wanted = step_movement(next, step, config);
    const bool moving = next.input.advance != 0.0F || next.input.strafe != 0.0F;
    const bool sprinting = can_act && moving && next.input.sprint && !next.sprint_cancelled && speed_percent >= 100 &&
                           has_stamina && next.dash_ticks_left == 0;
    const bool dashed = next.dashes > before.dashes;
    spend_stamina(world, entity, config, rest, sprint_milli, dashed, sprinting);
    if (dashed) {
        // Shown to every machine: the dodge and its direction relative to the look.
        gameplay_api::change_shown_actions(world, entity, [&](gameplay_api::ShownActions& shown) {
            ++shown.dodges;
            shown.dodge_direction = dodge_relative_to_look(next.dash_direction, yaw);
        });
    }
    set_state(world, entity, next);
    world.add<api::PhysicsVelocitySet>(entity, api::PhysicsVelocitySet{.value = wanted});
}

}  // namespace

// `value` wrapped into [0, turn) (Rust's rem_euclid), without libm: exact within two turns, the same bits everywhere.
[[nodiscard]] float wrapped(float value, float turn) {
    const float rest = value - (static_cast<float>(math::to_i32_truncated(value / turn)) * turn);
    return rest < 0.0F ? rest + turn : rest;
}

std::string input_line(const PlayerInput& input, LookAngles view) {
    return std::format("movement.input {} {} {} {} {} {} {}", api::display_number(input.strafe),
                       api::display_number(input.advance), api::display_number(view.yaw),
                       api::display_number(view.pitch), input.sprint ? 1 : 0, input.jump ? 1 : 0, input.dash ? 1 : 0);
}

// Gives every player that has a character body its movement state and the engine's step handling.
void attach_state(api::World& world) {
    std::vector<api::Entity> fresh;
    world.for_each_named_in_name_order<const PlayerId, const api::PhysicsBody>(
        [&](api::Entity entity, const PlayerId&, const api::PhysicsBody& body) {
            if (body.kind == api::PhysicsBodyKind::Character && !world.has<MovementState>(entity) &&
                !world.has<api::RetiredEntity>(entity)) {
                fresh.push_back(entity);
            }
        });
    const auto& config = world.resource<const MovementConfig>();
    const api::CharacterStepping stepping{.max_step_height = config.step_height,
                                          .max_slope_degrees = config.max_slope_degrees};
    for (const api::Entity entity : fresh) {
        world.add<MovementState>(entity);
        world.add<api::CharacterStepping>(entity, stepping);
        if (!world.has<LookAngles>(entity)) {
            world.add<LookAngles>(entity);
        }
    }
}

void send_input(api::World& world) {
    // A replay runs the recorded inputs; this tick's mouse movement is not new.
    if (world.resource<const api::NetReplaying>().replaying) {
        return;
    }
    const auto local = gameplay_api::local_player_id(world.resource<const api::NetLocalClient>(),
                                                     world.resource<const gameplay_api::SoloPlayer>());
    if (!local) {
        return;
    }
    std::optional<api::Entity> mine;
    for (const api::Entity entity : movers(world)) {
        if (world.get<const PlayerId>(entity) == *local) {
            mine = entity;
            break;
        }
    }
    auto& aim = world.resource<LocalAim>().aim;
    if (!mine) {
        aim.reset();
        return;
    }
    LookAngles view = aim.value_or(world.get<const LookAngles>(*mine));
    for (const auto& respawn : gameplay_api::read_messages<gameplay_api::PlayerRespawned>(world)) {
        if (respawn.player == *local) {
            view = LookAngles{.yaw = respawn.spawn.yaw, .pitch = 0.0F};
        }
    }
    const auto& config = world.resource<const MovementConfig>();
    const auto& analog = world.resource<const api::AnalogInput>();
    const auto& actions = world.resource<const api::InputActions>();
    const math::Vec2 look = analog.look();
    // Kept within one turn so the number stays precise over a long session.
    view.yaw = wrapped(view.yaw - (look.x * config.mouse_sensitivity), 2.0F * math::pi);
    view.pitch = math::clamp(view.pitch - (look.y * config.mouse_sensitivity), -config.max_pitch, config.max_pitch);
    aim = view;
    const PlayerInput input{.strafe = analog.axis(strafe_axis),
                            .advance = analog.axis(advance_axis),
                            .sprint = actions.is_held("movement_sprint"),
                            .jump = actions.is_held("movement_jump"),
                            .dash = actions.is_held("movement_dash")};
    auto& queue = world.resource<api::NetInputQueue>();
    if (queue.accepting) {
        queue.push(input_line(input, view));
        return;
    }
    MovementState state = world.get<const MovementState>(*mine);
    state.input = input;
    set_state(world, *mine, state);
    if (view != world.get<const LookAngles>(*mine)) {
        world.add<LookAngles>(*mine, view);
    }
}

void move_characters(api::World& world) {
    // A copy: moving adds components and resources must not be referenced across that.
    const MovementConfig config = world.resource<const MovementConfig>();
    const api::DurationNs tick = world.resource<const api::FixedTime>().timestep_ns();
    const std::uint32_t rest = gameplay_api::ticks_from_seconds(config.stamina_rest_seconds, tick);
    const float seconds = static_cast<float>(tick) / 1.0e9F;
    const auto sprint_milli = static_cast<std::uint32_t>(
        math::to_i32_rounded(config.sprint_stamina_per_second * static_cast<float>(gameplay_api::milli) * seconds));
    for (const api::Entity entity : movers(world)) {
        move_one(world, entity, config, tick, rest, sprint_milli);
    }
}

void teleport_respawned(api::World& world) {
    const auto respawns = gameplay_api::read_messages<gameplay_api::PlayerRespawned>(world);
    if (respawns.empty()) {
        return;
    }
    const auto size = world.resource<const gameplay_api::CharacterSize>();
    const std::vector<api::Entity> players = movers(world);
    for (const auto& message : respawns) {
        for (const api::Entity entity : players) {
            if (world.get<const PlayerId>(entity) != message.player) {
                continue;
            }
            // A new life: no dash or jump carries over. The held input stays.
            const MovementState old = world.get<const MovementState>(entity);
            set_state(world, entity, MovementState{.input = old.input, .jumps = old.jumps, .dashes = old.dashes});
            world.add<LookAngles>(entity, LookAngles{.yaw = message.spawn.yaw, .pitch = 0.0F});
            // The velocity this tick's movement asked for belongs to the old place.
            world.remove<api::PhysicsVelocitySet>(entity);
            world.add<api::PhysicsTeleport>(entity, api::PhysicsTeleport{.position = size.center(message.spawn.feet)});
        }
    }
}

// Jumps and dashes, heard from the character. Derived from the counts in the synced state: this machine predicts its
// own and learns of the others' when their state arrives. The first sight of a player is silent (it may be old).
void play_movement_sounds(api::World& world) {
    const auto& config = world.resource<const MovementConfig>();
    const auto client = world.resource<const api::NetLocalClient>();
    auto& seen = world.resource<MovementSoundsSeen>().players;
    auto& sounds = world.resource<api::SoundEvents>();
    world.for_each_named_in_name_order<const PlayerId, const MovementState, const api::Transform>(
        [&](api::Entity entity, const PlayerId& player, const MovementState& state, const api::Transform& transform) {
            if (world.has<api::RetiredEntity>(entity)) {
                return;
            }
            const std::pair<std::uint32_t, std::uint32_t> now{state.jumps, state.dashes};
            const auto [found, is_new] = seen.try_emplace(player.value, now);
            if (is_new) {
                return;
            }
            const std::pair<std::uint32_t, std::uint32_t> before = found->second;
            found->second = now;
            const auto play = [&](const std::optional<gameplay_api::SoundCue>& cue, const char* what,
                                  std::uint32_t count) {
                if (cue) {
                    sounds.play(cue->event(std::format("move/{}/{}/{}", player.value, what, count),
                                           transform.translation, gameplay_api::event_time(client, player)));
                }
            };
            if (now.first > before.first) {
                play(config.jump_sound, "jump", now.first);
            }
            if (now.second > before.second) {
                play(config.dash_sound, "dash", now.second);
            }
        });
}

}  // namespace retreat::modules_character_movement
