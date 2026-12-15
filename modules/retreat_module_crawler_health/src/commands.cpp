// `crawler_health.*` and its assertions (port of commands.rs).
#include <cstdint>
#include <expected>
#include <format>
#include <string>

#include "retreat_combat_kit/who.hpp"
#include "retreat_engine_api/intangible.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_module_crawler_health/recovery.hpp"
#include "systems.hpp"

namespace retreat::modules_crawler_health {

namespace {

using engine_api::CommandArgs;
using engine_api::CommandError;
using engine_api::CommandOutcome;
using engine_api::CommandResult;

[[nodiscard]] std::expected<engine_api::Entity, CommandError> entity_at(engine_api::World& world,
                                                                        const CommandArgs& args) {
    const auto name = args.parse<std::string>(0, "entity");
    if (!name) {
        return std::unexpected(name.error());
    }
    const auto entity = combat_kit::named(world, *name);
    if (!entity) {
        return std::unexpected(args.failure(std::format("there is no entity `{}`", *name)));
    }
    return *entity;
}

[[nodiscard]] std::expected<gameplay_api::Health, CommandError> health_of(engine_api::World& world,
                                                                          const CommandArgs& args) {
    const auto entity = entity_at(world, args);
    if (!entity) {
        return std::unexpected(entity.error());
    }
    const auto* health = world.try_get<const gameplay_api::Health>(*entity);
    if (health == nullptr) {
        return std::unexpected(args.failure(std::format("`{}` has no hit points", args.rest(0).front())));
    }
    return *health;
}

}  // namespace

// `crawler_health.hurt <entity> <amount>`: a hit from the world (no attacker), judged like any.
CommandResult hurt_command(engine_api::World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto amount = args.parse<std::uint32_t>(1, "amount");
    if (!amount) {
        return std::unexpected(amount.error());
    }
    const auto target = entity_at(world, args);
    if (!target) {
        return std::unexpected(target.error());
    }
    const auto* transform = world.try_get<const engine_api::Transform>(*target);
    gameplay_api::write_message(world, gameplay_api::HitRequested{.target = *target,
                                                                  .attacker = std::nullopt,
                                                                  .amount = *amount,
                                                                  .kind = gameplay_api::HitKind::Melee,
                                                                  .from = transform != nullptr
                                                                              ? transform->translation
                                                                              : gameplay_api::Vec3{}});
    return CommandOutcome::proceed();
}

// `crawler_health.test_heal`: a player request; the character is alive at full health again.
CommandResult test_heal_command(engine_api::World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    if (!gameplay_api::route_request(world, "crawler_health.test_heal")) {
        return CommandOutcome::proceed();
    }
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto body = gameplay_api::playing_body(world, *player);
    if (!body) {
        return gameplay_api::refused(world, args, "you are not playing a character");
    }
    auto* health = world.try_get<gameplay_api::Health>(body->entity);
    if (health == nullptr) {
        return gameplay_api::refused(world, args, "the character has no hit points yet");
    }
    *health = gameplay_api::Health::full(health->max());
    world.add<HealthRecovery>(body->entity);
    world.remove<engine_api::Intangible>(body->entity);
    return CommandOutcome::proceed();
}

// `assert.crawler_health <entity> <points>`.
CommandResult assert_health_command(engine_api::World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::uint32_t>(1, "points");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto health = health_of(world, args);
    if (!health) {
        return std::unexpected(health.error());
    }
    if (health->current() != *expected) {
        return std::unexpected(args.failure(std::format("it has {} of {} hit points, expected {}", health->current(),
                                                        health->max(), *expected)));
    }
    return CommandOutcome::proceed();
}

// `assert.crawler_health_below <entity> <points>` (crawler phase 6): fewer hit points than that. For a network script
// that waits for damage it cannot time exactly: recovery moves the exact value on before a loaded client may see it.
CommandResult assert_health_below_command(engine_api::World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto limit = args.parse<std::uint32_t>(1, "points");
    if (!limit) {
        return std::unexpected(limit.error());
    }
    const auto health = health_of(world, args);
    if (!health) {
        return std::unexpected(health.error());
    }
    if (health->current() >= *limit) {
        return std::unexpected(args.failure(std::format("it has {} of {} hit points, expected fewer than {}",
                                                        health->current(), health->max(), *limit)));
    }
    return CommandOutcome::proceed();
}

// `assert.crawler_dead <entity>`.
CommandResult assert_dead_command(engine_api::World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto health = health_of(world, args);
    if (!health) {
        return std::unexpected(health.error());
    }
    if (health->is_alive()) {
        return std::unexpected(args.failure(std::format("it is alive with {} hit points", health->current())));
    }
    return CommandOutcome::proceed();
}

// `assert.hit_stun <entity> <on|off>` (the hit reaction rule, 2026-12-09): whether the entity reels from a hit now
// (the contract's HitStun), so a script waits for the reaction to end before it acts, as a player must
// (`wait_until 30 assert.hit_stun <entity> off`).
CommandResult assert_hit_stun_command(engine_api::World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto word = args.parse<std::string>(1, "on|off");
    if (!word) {
        return std::unexpected(word.error());
    }
    if (*word != "on" && *word != "off") {
        return std::unexpected(args.failure(std::format("`{}` is not `on` or `off`", *word)));
    }
    const bool expected = *word == "on";
    const auto target = entity_at(world, args);
    if (!target) {
        return std::unexpected(target.error());
    }
    const auto* stun = world.try_get<const gameplay_api::HitStun>(*target);
    if (gameplay_api::is_stunned(stun) != expected) {
        const std::uint32_t left = stun != nullptr ? stun->ticks_left : 0;
        return std::unexpected(args.failure(std::format("expected the hit stun {}, it has {} ticks left",
                                                        expected ? "on" : "off", left)));
    }
    return CommandOutcome::proceed();
}

}  // namespace retreat::modules_crawler_health
