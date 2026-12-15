// `movement.*` and `assert.movement_*`. Clients may send only `movement.input`.
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <utility>

#include "internal.hpp"
#include "retreat_coresdk_math/scalar.hpp"
#include "retreat_coresdk_math/trig.hpp"
#include "retreat_engine_api/analog_input.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_character_movement/config.hpp"

namespace retreat::modules_character_movement {
namespace {

namespace api = engine_api;
namespace math = coresdk_math;
using gameplay_api::LookAngles;
using gameplay_api::PlayerId;
using gameplay_api::Vec3;

template <class T>
using Parsed = std::expected<T, api::CommandError>;

[[nodiscard]] std::string number(float value) {
    return api::display_number(value);
}

[[nodiscard]] Parsed<float> finite(const api::CommandArgs& args, std::size_t index, const char* name) {
    const auto value = args.parse<float>(index, name);
    if (!value) {
        return std::unexpected(value.error());
    }
    if (!std::isfinite(*value)) {
        return std::unexpected(args.failure(std::format("<{}> must be a finite number, got {}", name, number(*value))));
    }
    return *value;
}

[[nodiscard]] Parsed<float> axis(const api::CommandArgs& args, std::size_t index, const char* name) {
    return finite(args, index, name).transform([](float value) { return math::clamp(value, -1.0F, 1.0F); });
}

[[nodiscard]] Parsed<bool> button(const api::CommandArgs& args, std::size_t index, const char* name) {
    const auto value = args.parse<std::uint8_t>(index, name);
    if (!value) {
        return std::unexpected(value.error());
    }
    if (*value > 1) {
        return std::unexpected(args.failure(std::format("<{}> must be 0 or 1, got {}", name, *value)));
    }
    return *value == 1;
}

[[nodiscard]] std::optional<PlayerId> local_player(api::World& world) {
    return gameplay_api::local_player_id(world.resource<const api::NetLocalClient>(),
                                         world.resource<const gameplay_api::SoloPlayer>());
}

// The first live entity of `player` that has the components `Ts`.
template <class... Ts>
[[nodiscard]] std::optional<api::Entity> entity_of(api::World& world, PlayerId player) {
    std::optional<api::Entity> found;
    world.for_each_named_in_name_order<const PlayerId>([&](api::Entity entity, const PlayerId& id) {
        if (!found && id == player && !world.has<api::RetiredEntity>(entity) && (world.has<Ts>(entity) && ...)) {
            found = entity;
        }
    });
    return found;
}

// A character with state, position and velocity.
[[nodiscard]] Parsed<api::Entity> character(api::World& world, const api::CommandArgs& args, PlayerId player) {
    const auto found = entity_of<MovementState, api::Transform, api::PhysicsVelocity>(world, player);
    if (!found) {
        return std::unexpected(args.failure(std::format("player {} has no character", player.value)));
    }
    return *found;
}

// `<player> <value>`: the two arguments of the boolean asserts.
[[nodiscard]] Parsed<std::pair<PlayerId, bool>> player_and_flag(const api::CommandArgs& args, const char* name) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto player = args.parse<std::uint32_t>(0, "player");
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto flag = args.parse<bool>(1, name);
    if (!flag) {
        return std::unexpected(flag.error());
    }
    return std::pair(PlayerId{.value = *player}, *flag);
}

[[nodiscard]] const char* word(bool value) {
    return value ? "true" : "false";
}

[[nodiscard]] std::string point(Vec3 value) {
    return std::format("[{}, {}, {}]", number(value.x), number(value.y), number(value.z));
}

// The finite numbers `args[first..first + N]`.
template <std::size_t N>
[[nodiscard]] Parsed<std::array<float, N>> numbers(const api::CommandArgs& args, std::size_t first,
                                                   const std::array<const char*, N>& names) {
    std::array<float, N> values{};
    for (std::size_t index = 0; index < N; ++index) {
        const auto value = finite(args, first + index, names[index]);
        if (!value) {
            return std::unexpected(value.error());
        }
        values[index] = *value;
    }
    return values;
}

}  // namespace

// `movement.input`: the input of the player who sent it (without a sender, this machine's player).
api::CommandResult input_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(7); !count) {
        return std::unexpected(count.error());
    }
    const auto strafe = axis(args, 0, "strafe");
    if (!strafe) {
        return std::unexpected(strafe.error());
    }
    const auto advance = axis(args, 1, "advance");
    if (!advance) {
        return std::unexpected(advance.error());
    }
    const auto sprint = button(args, 4, "sprint");
    if (!sprint) {
        return std::unexpected(sprint.error());
    }
    const auto jump = button(args, 5, "jump");
    if (!jump) {
        return std::unexpected(jump.error());
    }
    const auto dash = button(args, 6, "dash");
    if (!dash) {
        return std::unexpected(dash.error());
    }
    const auto view = numbers<2>(args, 2, {"yaw", "pitch"});
    if (!view) {
        return std::unexpected(view.error());
    }
    const auto sender = world.resource<const api::NetCommandSender>().client_id;
    std::optional<PlayerId> player;
    if (sender) {
        player = PlayerId{.value = *sender};
    } else {
        player = local_player(world);
    }
    if (!player) {
        return std::unexpected(args.failure("this machine has no player; send it from a client or use spawn.solo"));
    }
    const auto body = entity_of<MovementState, LookAngles>(world, *player);
    if (!body) {
        // Normal for a client: its inputs can cross its character appearing or leaving.
        if (sender) {
            return api::CommandOutcome::proceed();
        }
        return std::unexpected(args.failure(std::format("player {} has no character", player->value)));
    }
    const float max_pitch = world.resource<const MovementConfig>().max_pitch;
    MovementState state = world.get<const MovementState>(*body);
    state.input = {.strafe = *strafe, .advance = *advance, .sprint = *sprint, .jump = *jump, .dash = *dash};
    world.add<MovementState>(*body, state);
    world.add<LookAngles>(*body,
                          LookAngles{.yaw = (*view)[0], .pitch = math::clamp((*view)[1], -max_pitch, max_pitch)});
    return api::CommandOutcome::proceed();
}

// `movement.capture_cursor` (the left mouse button): takes the cursor for mouse look, but only while this machine's
// player has a character to move. Before that (a login or character screen) a click does nothing here, so the cursor
// stays visible for the screen's buttons and fields.
api::CommandResult capture_cursor_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    const auto local = local_player(world);
    if (!local || !entity_of<MovementState>(world, *local)) {
        return api::CommandOutcome::proceed();
    }
    if (auto* cursor = world.try_resource<api::CursorCapture>()) {
        cursor->wanted = true;
    }
    return api::CommandOutcome::proceed();
}

// `movement.look`: turns this machine's view, as the mouse would.
api::CommandResult look_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto view = numbers<2>(args, 0, {"yaw", "pitch"});
    if (!view) {
        return std::unexpected(view.error());
    }
    if (!local_player(world)) {
        return std::unexpected(args.failure("this machine has no player"));
    }
    const float max_pitch = world.resource<const MovementConfig>().max_pitch;
    world.resource<LocalAim>().aim =
        LookAngles{.yaw = (*view)[0], .pitch = math::clamp((*view)[1], -max_pitch, max_pitch)};
    return api::CommandOutcome::proceed();
}

api::CommandResult assert_grounded_command(api::World& world, const api::CommandArgs& args) {
    const auto wanted = player_and_flag(args, "grounded");
    if (!wanted) {
        return std::unexpected(wanted.error());
    }
    const auto [player, expected] = *wanted;
    const auto body = character(world, args, player);
    if (!body) {
        return std::unexpected(body.error());
    }
    const bool grounded = world.get<const MovementState>(*body).grounded;
    if (grounded != expected) {
        return std::unexpected(args.failure(
            std::format("player {} grounded is {}, expected {}", player.value, word(grounded), word(expected))));
    }
    return api::CommandOutcome::proceed();
}

// `assert.movement_sprinting <player> <true|false>`: the contract's Sprinting of the character.
api::CommandResult assert_sprinting_command(api::World& world, const api::CommandArgs& args) {
    const auto wanted = player_and_flag(args, "sprinting");
    if (!wanted) {
        return std::unexpected(wanted.error());
    }
    const auto [player, expected] = *wanted;
    const auto body = gameplay_api::character_of(world, player);
    if (!body) {
        return std::unexpected(args.failure(std::format("player {} has no character", player.value)));
    }
    const auto* current = world.try_get<const gameplay_api::Sprinting>(*body);
    const bool sprinting = current != nullptr && current->sprinting;
    if (sprinting != expected) {
        return std::unexpected(args.failure(
            std::format("player {} sprinting is {}, expected {}", player.value, word(sprinting), word(expected))));
    }
    return api::CommandOutcome::proceed();
}

api::CommandResult assert_speed_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(3); !count) {
        return std::unexpected(count.error());
    }
    const auto id = args.parse<std::uint32_t>(0, "player");
    if (!id) {
        return std::unexpected(id.error());
    }
    const auto wanted = numbers<2>(args, 1, {"metres per second", "tolerance"});
    if (!wanted) {
        return std::unexpected(wanted.error());
    }
    const auto [expected, tolerance] = *wanted;
    const auto body = character(world, args, PlayerId{.value = *id});
    if (!body) {
        return std::unexpected(body.error());
    }
    const Vec3 velocity = world.get<const api::PhysicsVelocity>(*body).linear;
    const float speed = std::sqrt((velocity.x * velocity.x) + (velocity.z * velocity.z));
    if (math::abs_of(speed - expected) > tolerance) {
        return std::unexpected(
            args.failure(std::format("player {} moves at {} m/s along the ground, expected {} within {}", *id,
                                     number(speed), number(expected), number(tolerance))));
    }
    return api::CommandOutcome::proceed();
}

api::CommandResult assert_near_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(5); !count) {
        return std::unexpected(count.error());
    }
    // `me`: this machine's player (a network client does not know its player id).
    const auto who = args.parse<std::string>(0, "player");
    if (!who) {
        return std::unexpected(who.error());
    }
    std::optional<PlayerId> player;
    if (*who == "me") {
        player = local_player(world);
        if (!player) {
            return std::unexpected(args.failure("this machine has no player"));
        }
    } else {
        const auto id = args.parse<std::uint32_t>(0, "player (a number or `me`)");
        if (!id) {
            return std::unexpected(id.error());
        }
        player = PlayerId{.value = *id};
    }
    const auto wanted = numbers<4>(args, 1, {"feet x", "feet y", "feet z", "tolerance"});
    if (!wanted) {
        return std::unexpected(wanted.error());
    }
    const auto [x, y, z, tolerance] = *wanted;
    const auto body = character(world, args, *player);
    if (!body) {
        return std::unexpected(body.error());
    }
    const Vec3 expected{x, y, z};
    const Vec3 feet =
        world.resource<const gameplay_api::CharacterSize>().feet(world.get<const api::Transform>(*body).translation);
    if (math::length(feet - expected) > tolerance) {
        return std::unexpected(args.failure(std::format("player {} stands at {}, expected {} within {}", player->value,
                                                        point(feet), point(expected), number(tolerance))));
    }
    return api::CommandOutcome::proceed();
}

// The view the simulation has for a player (a script waits on it to hear another client).
api::CommandResult assert_look_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(3); !count) {
        return std::unexpected(count.error());
    }
    const auto id = args.parse<std::uint32_t>(0, "player");
    if (!id) {
        return std::unexpected(id.error());
    }
    const auto wanted = numbers<2>(args, 1, {"yaw", "tolerance"});
    if (!wanted) {
        return std::unexpected(wanted.error());
    }
    const auto [expected, tolerance] = *wanted;
    const auto body = entity_of<LookAngles>(world, PlayerId{.value = *id});
    if (!body) {
        return std::unexpected(args.failure(std::format("player {} has no view", *id)));
    }
    const float yaw = world.get<const LookAngles>(*body).yaw;
    // The shorter way round the circle.
    const float turn = 2.0F * math::pi;
    const float difference = wrapped(yaw - expected, turn);
    if (math::min_of(difference, turn - difference) > tolerance) {
        return std::unexpected(args.failure(std::format("player {} looks towards yaw {}, expected {} within {}", *id,
                                                        number(yaw), number(expected), number(tolerance))));
    }
    return api::CommandOutcome::proceed();
}

}  // namespace retreat::modules_character_movement
