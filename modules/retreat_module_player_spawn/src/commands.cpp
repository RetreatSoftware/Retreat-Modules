// `spawn.*`. None is allowed for clients: joining the server is what spawns a client's character.
#include <cmath>
#include <format>

#include "internal.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_module_player_spawn/config.hpp"
#include "retreat_module_player_spawn/spawn.hpp"

namespace retreat::modules_player_spawn {
namespace {

namespace api = engine_api;
using gameplay_api::PlayerId;

[[nodiscard]] std::expected<PlayerId, api::CommandError> one_player(const api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto id = args.parse<std::uint32_t>(0, "player");
    if (!id) {
        return std::unexpected(id.error());
    }
    return PlayerId{.value = *id};
}

}  // namespace

api::CommandResult join_command(api::World& world, const api::CommandArgs& args) {
    const auto player = one_player(args);
    if (!player) {
        return std::unexpected(player.error());
    }
    if (const auto spawned = spawn_character(world, *player); !spawned) {
        return std::unexpected(args.failure(spawned.error().message));
    }
    return api::CommandOutcome::proceed();
}

api::CommandResult solo_command(api::World& world, const api::CommandArgs& args) {
    const auto player = one_player(args);
    if (!player) {
        return std::unexpected(player.error());
    }
    if (const auto current = world.resource<const gameplay_api::SoloPlayer>().player) {
        return std::unexpected(args.failure(std::format("player {} is already the solo player", current->value)));
    }
    if (const auto spawned = spawn_character(world, *player); !spawned) {
        return std::unexpected(args.failure(spawned.error().message));
    }
    world.resource<gameplay_api::SoloPlayer>().player = *player;
    return api::CommandOutcome::proceed();
}

api::CommandResult leave_command(api::World& world, const api::CommandArgs& args) {
    const auto player = one_player(args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto body = gameplay_api::character_of(world, *player);
    if (!body) {
        return std::unexpected(args.failure(std::format("there is no player {}", player->value)));
    }
    world.add<api::RemovePhysicsBody>(*body);
    auto& solo = world.resource<gameplay_api::SoloPlayer>();
    if (solo.player == *player) {
        solo.player.reset();
    }
    return api::CommandOutcome::proceed();
}

// `spawn.set_linger_seconds <seconds>`: sets PlayerSpawnConfig::linger_seconds for lingers that start from now on
// (0: never). For a test that must not wait the game's full linger; never allowed for clients, so a player cannot
// change it.
api::CommandResult set_linger_seconds_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto seconds = args.parse<float>(0, "seconds");
    if (!seconds) {
        return std::unexpected(seconds.error());
    }
    if (!(std::isfinite(*seconds) && *seconds >= 0.0F)) {
        return std::unexpected(
            args.failure(std::format("seconds must be 0 or more, got {}", api::display_number(*seconds))));
    }
    world.resource<PlayerSpawnConfig>().linger_seconds = *seconds;
    return api::CommandOutcome::proceed();
}

api::CommandResult assert_count_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::uint64_t>(0, "characters");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    // Characters leaving this tick are already marked for removal.
    std::uint64_t actual = 0;
    world.for_each_named_in_name_order<const PlayerId>([&](api::Entity entity, const PlayerId&) {
        if (!world.has<api::RetiredEntity>(entity) && !world.has<api::RemovePhysicsBody>(entity)) {
            ++actual;
        }
    });
    if (actual != *expected) {
        return std::unexpected(args.failure(std::format("there are {} players, expected {}", actual, *expected)));
    }
    return api::CommandOutcome::proceed();
}

}  // namespace retreat::modules_player_spawn
