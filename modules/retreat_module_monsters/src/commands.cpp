// `monsters.*` (scripts and tests) and the assertions about what the server decided (Rust `commands.rs`).
#include "commands.hpp"

#include <cmath>
#include <expected>
#include <format>
#include <string>
#include <vector>

#include "flat.hpp"
#include "retreat_combat_kit/who.hpp"
#include "retreat_engine_api/intangible.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/projectile.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_monsters/monster.hpp"
#include "systems.hpp"

namespace retreat::modules_monsters {

namespace {

using engine_api::CommandError;
using engine_api::CommandOutcome;
using engine_api::Entity;

std::string list_text(const std::vector<std::uint32_t>& values) {
    std::string text = "[";
    for (std::size_t index = 0; index < values.size(); ++index) {
        text += (index > 0 ? ", " : "") + std::to_string(values[index]);
    }
    return text + "]";
}

// The living monster of `spot`, if any.
std::optional<Entity> monster_of(World& world, const std::string& spot) {
    const auto& lives = world.resource<const SpotLives>().lives;
    const auto found = lives.find(spot);
    if (found == lives.end() || !found->second.alive.has_value()) {
        return std::nullopt;
    }
    return combat_kit::named(world, *found->second.alive);
}

std::expected<std::optional<Entity>, CommandError> spot_monster(World& world, const CommandArgs& args) {
    const auto spot = args.parse<std::string>(0, "spot");
    if (!spot) {
        return std::unexpected(spot.error());
    }
    const auto& lives = world.resource<const SpotLives>().lives;
    if (!lives.contains(*spot)) {
        std::string known;
        for (const auto& [name, life] : lives) {
            known += (known.empty() ? "" : ", ") + name;
        }
        return std::unexpected(args.failure(
            std::format("there is no monster spot `{}` (or none appeared yet); spots: {}", *spot, known)));
    }
    return monster_of(world, *spot);
}

std::expected<Entity, CommandError> living_monster(World& world, const CommandArgs& args) {
    const auto monster = spot_monster(world, args);
    if (!monster) {
        return std::unexpected(monster.error());
    }
    if (!monster->has_value()) {
        return std::unexpected(args.failure("its monster is dead"));
    }
    return **monster;
}

// The monsters this machine draws at `spot` (`all`: every one), living or dying, not retired.
std::vector<Entity> shown_at(World& world, const std::string& spot) {
    std::vector<Entity> shown;
    world.for_each_named_in_name_order<const Monster>([&](Entity entity, const Monster& monster) {
        if (world.has<engine_api::RetiredEntity>(entity) || world.has<engine_api::RemovePhysicsBody>(entity)) {
            return;
        }
        if (spot == "all" || monster.spot == spot) {
            shown.push_back(entity);
        }
    });
    return shown;
}

}  // namespace

CommandResult kill_all_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    std::vector<std::string> spots;
    for (const auto& [name, life] : world.resource<const SpotLives>().lives) {
        spots.push_back(name);
    }
    for (const std::string& spot : spots) {
        if (const std::optional<Entity> monster = monster_of(world, spot)) {
            const gameplay_api::Health* health = world.try_get<const gameplay_api::Health>(*monster);
            gameplay_api::write_message(world, gameplay_api::HitRequested{.target = *monster,
                                                                          .attacker = std::nullopt,
                                                                          .amount = health != nullptr ? health->max() : 0,
                                                                          .kind = gameplay_api::HitKind::Melee,
                                                                          .from = Vec3{}});
        }
    }
    return CommandOutcome::proceed();
}

CommandResult respawn_now_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    for (auto& [name, life] : world.resource<SpotLives>().lives) {
        life.respawn_ticks = 0;
    }
    return CommandOutcome::proceed();
}

CommandResult assert_count_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::size_t>(0, "alive");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    std::size_t alive = 0;
    for (const auto& [name, life] : world.resource<const SpotLives>().lives) {
        alive += life.alive.has_value() ? 1 : 0;
    }
    if (alive != *expected) {
        return std::unexpected(args.failure(std::format("{} monsters are alive, expected {}", alive, *expected)));
    }
    return CommandOutcome::proceed();
}

CommandResult assert_alive_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto monster = spot_monster(world, args);
    if (!monster) {
        return std::unexpected(monster.error());
    }
    if (!monster->has_value()) {
        return std::unexpected(args.failure("its monster is dead (waiting to come back)"));
    }
    return CommandOutcome::proceed();
}

CommandResult assert_dead_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto monster = spot_monster(world, args);
    if (!monster) {
        return std::unexpected(monster.error());
    }
    if (monster->has_value()) {
        return std::unexpected(args.failure("its monster is alive"));
    }
    return CommandOutcome::proceed();
}

CommandResult assert_mode_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::string>(1, "mode");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto monster = living_monster(world, args);
    if (!monster) {
        return std::unexpected(monster.error());
    }
    const Monster* found = world.try_get<const Monster>(*monster);
    const std::string mode = found != nullptr ? std::string(mode_word(found->mode)) : "none";
    if (mode != *expected) {
        return std::unexpected(args.failure(std::format("it is in mode {}, expected {}", mode, *expected)));
    }
    return CommandOutcome::proceed();
}

CommandResult assert_seen_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::size_t>(0, "count");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    // A dead monster's body stays for its death clip; it is not counted.
    std::size_t seen = 0;
    world.for_each_named_in_name_order<const Monster>([&](Entity entity, const Monster&) {
        if (world.has<engine_api::RetiredEntity>(entity) || world.has<engine_api::RemovePhysicsBody>(entity)) {
            return;
        }
        const gameplay_api::Health* health = world.try_get<const gameplay_api::Health>(entity);
        seen += (health == nullptr || health->is_alive()) ? 1 : 0;
    });
    if (seen != *expected) {
        return std::unexpected(args.failure(std::format("this machine has {} monsters, expected {}", seen, *expected)));
    }
    return CommandOutcome::proceed();
}

CommandResult special_cooldown_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(3); !count) {
        return std::unexpected(count.error());
    }
    const auto index = args.parse<std::size_t>(1, "index");
    if (!index) {
        return std::unexpected(index.error());
    }
    const auto seconds = args.parse<float>(2, "seconds");
    if (!seconds) {
        return std::unexpected(seconds.error());
    }
    if (!(std::isfinite(*seconds) && *seconds >= 0.0F)) {
        return std::unexpected(
            args.failure(std::format("seconds must be 0 or more, got {}", engine_api::display_number(*seconds))));
    }
    const auto monster = living_monster(world, args);
    if (!monster) {
        return std::unexpected(monster.error());
    }
    const Monster* found = world.try_get<const Monster>(*monster);
    if (found == nullptr) {
        return std::unexpected(args.failure("the spot's entity is not a monster"));
    }
    const std::string kind_id = found->kind;
    const MonsterKind* kind = world.resource<const MonstersConfig>().kind(kind_id);
    const std::size_t specials = kind != nullptr ? kind->specials.size() : 0;
    if (*index >= specials) {
        return std::unexpected(args.failure(
            std::format("kind `{}` has {} specials (numbered from 0), not number {}", kind_id, specials, *index)));
    }
    const engine_api::DurationNs timestep = world.resource<const engine_api::FixedTime>().timestep_ns();
    Brain* brain = world.try_get<Brain>(*monster);
    if (brain == nullptr) {
        return std::unexpected(args.failure("only the machine that decides the game has its brain"));
    }
    if (brain->special_cooldowns.size() < specials) {
        brain->special_cooldowns.resize(specials, 0);
    }
    brain->special_cooldowns[*index] = gameplay_api::ticks_from_seconds(*seconds, timestep);
    return CommandOutcome::proceed();
}

CommandResult assert_bite_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::uint32_t>(1, "ticks");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto monster = living_monster(world, args);
    if (!monster) {
        return std::unexpected(monster.error());
    }
    const Brain* brain = world.try_get<const Brain>(*monster);
    if (brain == nullptr) {
        return std::unexpected(args.failure("only the machine that decides the game knows its bites"));
    }
    if (brain->bite_hits.empty()) {
        return std::unexpected(args.failure(
            std::format("its last wind-up (began {} ticks ago) has hurt nobody yet", brain->windup_age)));
    }
    if (brain->bite_hits.front() != *expected) {
        return std::unexpected(args.failure(
            std::format("its bite hurt at tick {} of the wind-up, expected {} (all hits: {})", brain->bite_hits.front(),
                        *expected, list_text(brain->bite_hits))));
    }
    return CommandOutcome::proceed();
}

CommandResult assert_release_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::uint32_t>(1, "ticks");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto monster = living_monster(world, args);
    if (!monster) {
        return std::unexpected(monster.error());
    }
    const Brain* brain = world.try_get<const Brain>(*monster);
    if (brain == nullptr) {
        return std::unexpected(args.failure("only the machine that decides the game knows its releases"));
    }
    if (brain->releases.empty()) {
        return std::unexpected(args.failure(
            std::format("its last wind-up (began {} ticks ago) has thrown nothing yet", brain->windup_age)));
    }
    if (brain->releases.front() != *expected) {
        return std::unexpected(args.failure(
            std::format("its glob left at tick {} of the wind-up, expected {} (all: {})", brain->releases.front(),
                        *expected, list_text(brain->releases))));
    }
    return CommandOutcome::proceed();
}

CommandResult assert_releases_command(World& world, const CommandArgs& args) {
    const std::size_t count = args.rest(0).size();
    if (count < 2) {
        return std::unexpected(args.failure("expected <spot> <ticks...> (at least one tick)"));
    }
    std::vector<std::uint32_t> expected;
    for (std::size_t index = 1; index < count; ++index) {
        const auto tick = args.parse<std::uint32_t>(index, "ticks");
        if (!tick) {
            return std::unexpected(tick.error());
        }
        expected.push_back(*tick);
    }
    const auto monster = living_monster(world, args);
    if (!monster) {
        return std::unexpected(monster.error());
    }
    const Brain* brain = world.try_get<const Brain>(*monster);
    if (brain == nullptr) {
        return std::unexpected(args.failure("only the machine that decides the game knows its releases"));
    }
    if (brain->releases != expected) {
        return std::unexpected(args.failure(
            std::format("its last attack released at ticks {}, expected {} (began {} ticks ago)",
                        list_text(brain->releases), list_text(expected), brain->windup_age)));
    }
    return CommandOutcome::proceed();
}

CommandResult assert_relocated_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::uint32_t>(1, "ticks");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto monster = living_monster(world, args);
    if (!monster) {
        return std::unexpected(monster.error());
    }
    const Brain* brain = world.try_get<const Brain>(*monster);
    if (brain == nullptr) {
        return std::unexpected(args.failure("only the machine that decides the game knows its moves"));
    }
    if (!brain->relocated.has_value()) {
        return std::unexpected(args.failure(
            std::format("its last special (began {} ticks ago) has not moved it", brain->windup_age)));
    }
    const auto [age, mark] = *brain->relocated;
    if (age != *expected) {
        return std::unexpected(
            args.failure(std::format("it moved at tick {} of its special, expected {}", age, *expected)));
    }
    const engine_api::Transform* transform = world.try_get<const engine_api::Transform>(*monster);
    const Vec3 at = transform != nullptr ? transform->translation : Vec3{};
    const float off = flat_distance(at, mark);
    if (off > 0.5F) {
        return std::unexpected(args.failure(std::format("it stands {:.2f} m from its mark ({}, {}, {}) (at ({}, {}, {}))", off,
                                                        engine_api::display_number(mark.x), engine_api::display_number(mark.y),
                                                        engine_api::display_number(mark.z), engine_api::display_number(at.x),
                                                        engine_api::display_number(at.y), engine_api::display_number(at.z))));
    }
    return CommandOutcome::proceed();
}

CommandResult assert_special_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::uint32_t>(1, "index");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto spot = args.parse<std::string>(0, "spot");
    if (!spot) {
        return std::unexpected(spot.error());
    }
    const std::vector<Entity> found = shown_at(world, *spot);
    if (found.empty()) {
        return std::unexpected(args.failure(std::format(
            "this machine draws no monster at spot `{}` (wait for it to appear or for its model's first frame)", *spot)));
    }
    const Monster* monster = world.try_get<const Monster>(found.front());
    if (monster == nullptr) {
        return std::unexpected(args.failure("the spot's entity is not a monster"));
    }
    if (monster->special != *expected) {
        return std::unexpected(args.failure(
            std::format("its special is number {} (from 0), expected {}", monster->special, *expected)));
    }
    return CommandOutcome::proceed();
}

CommandResult assert_intangible_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::string>(1, "yes|no");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto spot = args.parse<std::string>(0, "spot");
    if (!spot) {
        return std::unexpected(spot.error());
    }
    const std::vector<Entity> found = shown_at(world, *spot);
    if (found.empty()) {
        return std::unexpected(args.failure(std::format(
            "this machine draws no monster at spot `{}` (wait for it to appear or for its model's first frame)", *spot)));
    }
    const bool intangible = world.has<engine_api::Intangible>(found.front());
    if (*expected == "yes" && intangible) {
        return CommandOutcome::proceed();
    }
    if (*expected == "no" && !intangible) {
        return CommandOutcome::proceed();
    }
    if (*expected == "yes") {
        return std::unexpected(args.failure("it can be hit (not intangible)"));
    }
    if (*expected == "no") {
        return std::unexpected(args.failure("it cannot be hit (intangible)"));
    }
    return std::unexpected(args.failure(std::format("expected yes or no, got `{}`", *expected)));
}

CommandResult assert_projectiles_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto spot = args.parse<std::string>(0, "spot");
    if (!spot) {
        return std::unexpected(spot.error());
    }
    const auto expected = args.parse<std::size_t>(1, "count");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const std::string prefix = std::format("monster_{}_", *spot);
    std::size_t flying = 0;
    world.for_each_named_in_name_order<const gameplay_api::Projectile>([&](Entity entity, const gameplay_api::Projectile& shot) {
        if (!world.has<engine_api::RetiredEntity>(entity) && shot.source == gameplay_api::ProjectileSource::Monster &&
            shot.shooter.starts_with(prefix)) {
            flying += 1;
        }
    });
    if (flying != *expected) {
        return std::unexpected(
            args.failure(std::format("this machine has {} globs of `{}`, expected {}", flying, *spot, *expected)));
    }
    return CommandOutcome::proceed();
}

}  // namespace retreat::modules_monsters
