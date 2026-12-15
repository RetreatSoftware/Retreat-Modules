// `health.*` and `assert.health*` (port of `commands.rs`). None is allowed for clients: only the server and scripts
// run them.
#include <expected>
#include <format>
#include <optional>
#include <string>
#include <vector>

#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/damage.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/spawn_choice.hpp"
#include "retreat_module_health/components.hpp"
#include "systems.hpp"

namespace retreat::modules_health {

namespace {

using engine_api::CommandArgs;
using engine_api::CommandError;
using engine_api::CommandOutcome;
using engine_api::CommandResult;
using gameplay_api::PlayerId;

[[nodiscard]] std::expected<PlayerId, CommandError> player_at(const CommandArgs& args, std::size_t index,
                                                              std::string_view name) {
    const auto id = args.parse<std::uint32_t>(index, name);
    if (!id) {
        return std::unexpected(id.error());
    }
    return PlayerId{.value = *id};
}

[[nodiscard]] std::expected<gameplay_api::Health, CommandError> health_of(engine_api::World& world,
                                                                          const CommandArgs& args, PlayerId player) {
    std::optional<gameplay_api::Health> found;
    world.for_each_named_in_name_order<const PlayerId, const gameplay_api::Health>(
        [&](engine_api::Entity entity, const PlayerId& id, const gameplay_api::Health& health) {
            if (!found && id == player && !world.has<engine_api::RetiredEntity>(entity)) {
                found = health;
            }
        });
    if (!found) {
        return std::unexpected(args.failure(
            std::format("there is no player {} with health (a player gets it in the tick it appears)", player.value)));
    }
    return *found;
}

// The one argument of a command about one player with health, and that health.
struct Subject {
    PlayerId player;
    gameplay_api::Health health;
};

[[nodiscard]] std::expected<Subject, CommandError> subject(engine_api::World& world, const CommandArgs& args,
                                                           std::size_t argument_count) {
    if (const auto count = args.expect_count(argument_count); !count) {
        return std::unexpected(count.error());
    }
    const auto player = player_at(args, 0, "player");
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto health = health_of(world, args, *player);
    if (!health) {
        return std::unexpected(health.error());
    }
    return Subject{.player = *player, .health = *health};
}

}  // namespace

CommandResult add_dummy_command(engine_api::World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto player = player_at(args, 0, "player");
    if (!player) {
        return std::unexpected(player.error());
    }
    const std::string name = gameplay_api::player_entity_name(*player);
    if (!world.ensure_name_is_free(name)) {
        return std::unexpected(args.failure(std::format("an entity named `{}` already exists", name)));
    }
    const auto size = world.resource<gameplay_api::CharacterSize>();
    std::vector<gameplay_api::Vec3> occupied;
    std::size_t players = 0;
    world.for_each_named_in_name_order<const PlayerId>([&](engine_api::Entity entity, const PlayerId&) {
        ++players;
        if (const auto* transform = world.try_get<const engine_api::Transform>(entity)) {
            occupied.push_back(size.feet(transform->translation));
        }
    });
    if (players >= gameplay_api::max_players) {
        return std::unexpected(args.failure(std::format("there are already {} players", gameplay_api::max_players)));
    }
    const auto& points = world.resource<gameplay_api::SpawnPoints>().points;
    const auto chosen = gameplay_api::choose_spawn_point(points, occupied);
    const gameplay_api::Vec3 feet = chosen ? points[*chosen].feet : gameplay_api::Vec3{};
    const auto entity = world.spawn_named(name);
    if (!entity) {
        return std::unexpected(args.failure(std::format("cannot spawn `{}`", name)));
    }
    world.add<PlayerId>(*entity, *player);
    world.add<HealthDummy>(*entity);
    world.add<engine_api::Transform>(*entity, engine_api::Transform{.translation = size.center(feet)});
    return CommandOutcome::proceed();
}

// Dummies have no owner that would move them, so this module does.
void move_dummies_to_spawn(engine_api::World& world) {
    const auto size = world.resource<gameplay_api::CharacterSize>();
    for (const auto& message : gameplay_api::read_messages<gameplay_api::PlayerRespawned>(world)) {
        world.for_each_named_in_name_order<const PlayerId, engine_api::Transform>(
            [&](engine_api::Entity entity, const PlayerId& player, engine_api::Transform& transform) {
                if (player == message.player && world.has<HealthDummy>(entity) &&
                    !world.has<engine_api::RetiredEntity>(entity)) {
                    transform.translation = size.center(message.spawn.feet);
                }
            });
    }
}

CommandResult damage_command(engine_api::World& world, const CommandArgs& args) {
    const bool has_attacker = !args.rest(2).empty();
    if (const auto count = args.expect_count(has_attacker ? 3 : 2); !count) {
        return std::unexpected(count.error());
    }
    const auto target = player_at(args, 0, "player");
    if (!target) {
        return std::unexpected(target.error());
    }
    const auto amount = args.parse<std::uint32_t>(1, "amount");
    if (!amount) {
        return std::unexpected(amount.error());
    }
    std::optional<PlayerId> attacker;
    if (has_attacker) {
        const auto parsed = player_at(args, 2, "attacker");
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        attacker = *parsed;
    }
    if (const auto health = health_of(world, args, *target); !health) {
        return std::unexpected(health.error());
    }
    gameplay_api::write_message(
        world, gameplay_api::DamageRequested{
                   .target = *target,
                   .amount = *amount,
                   .attacker = attacker,
                   .cause = attacker ? gameplay_api::DamageCause::Hitscan : gameplay_api::DamageCause::World});
    return CommandOutcome::proceed();
}

CommandResult kill_command(engine_api::World& world, const CommandArgs& args) {
    const auto target = subject(world, args, 1);
    if (!target) {
        return std::unexpected(target.error());
    }
    gameplay_api::write_message(world, KillRequested{.player = target->player});
    return CommandOutcome::proceed();
}

CommandResult assert_health_command(engine_api::World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto player = player_at(args, 0, "player");
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto expected = args.parse<std::uint32_t>(1, "hit points");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto health = health_of(world, args, *player);
    if (!health) {
        return std::unexpected(health.error());
    }
    if (health->current() != *expected) {
        return std::unexpected(args.failure(
            std::format("player {} has {} hit points, expected {}", player->value, health->current(), *expected)));
    }
    return CommandOutcome::proceed();
}

CommandResult assert_dead_command(engine_api::World& world, const CommandArgs& args) {
    const auto target = subject(world, args, 1);
    if (!target) {
        return std::unexpected(target.error());
    }
    if (target->health.is_alive()) {
        return std::unexpected(args.failure(
            std::format("player {} is alive with {} hit points", target->player.value, target->health.current())));
    }
    return CommandOutcome::proceed();
}

}  // namespace retreat::modules_health
