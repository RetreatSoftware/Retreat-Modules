// `progression.*` and its assertions (port of commands.rs).
#include <algorithm>
#include <cstdint>
#include <expected>
#include <format>
#include <string>
#include <vector>

#include "retreat_combat_kit/who.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/progression.hpp"
#include "retreat_gameplay_api/stats.hpp"
#include "systems.hpp"

namespace retreat::modules_progression {

namespace {

using engine_api::CommandArgs;
using engine_api::CommandError;
using engine_api::CommandOutcome;
using engine_api::CommandResult;
using gameplay_api::CharacterProgress;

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

[[nodiscard]] std::expected<CharacterProgress, CommandError> progress_of(engine_api::World& world,
                                                                         const CommandArgs& args) {
    const auto body = entity_at(world, args);
    if (!body) {
        return std::unexpected(body.error());
    }
    const auto* progress = world.try_get<const CharacterProgress>(*body);
    if (progress == nullptr) {
        return std::unexpected(args.failure("it has no progress (not a playing character yet)"));
    }
    return *progress;
}

[[nodiscard]] std::string joined(const std::vector<std::string>& words) {
    std::string text;
    for (const std::string& word : words) {
        text += (text.empty() ? "" : ", ") + word;
    }
    return text;
}

}  // namespace

// `progression.choose_class <class>`: a player request; allowed once, from the choosing level.
CommandResult choose_class_command(engine_api::World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto class_name = args.parse<std::string>(0, "class");
    if (!class_name) {
        return std::unexpected(class_name.error());
    }
    if (!gameplay_api::route_request(world, std::format("progression.choose_class {}", *class_name))) {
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
    const auto catalog = world.resource<gameplay_api::ClassCatalog>();
    const gameplay_api::ClassDef* chosen = catalog.class_of(*class_name);
    if (chosen == nullptr) {
        std::vector<std::string> known;
        known.reserve(catalog.classes.size());
        for (const auto& each : catalog.classes) {
            known.push_back(each.id);
        }
        return gameplay_api::refused(world, args,
                                     std::format("there is no class `{}`; classes: {}", *class_name, joined(known)));
    }
    auto* progress = world.try_get<CharacterProgress>(body->entity);
    if (progress == nullptr) {
        return gameplay_api::refused(world, args, "the character's progress is not loaded yet");
    }
    if (progress->class_id) {
        return gameplay_api::refused(world, args, "the character already has a class");
    }
    if (progress->level < catalog.choose_at_level) {
        const std::string why = std::format("a class is chosen at level {}; the character is level {}",
                                            catalog.choose_at_level, progress->level);
        gameplay_api::show_item_notice(world, body->entity, why);
        return gameplay_api::refused(world, args, why);
    }
    progress->class_id = chosen->id;
    return CommandOutcome::proceed();
}

// `progression.test_xp <amount>`: a player request; experience from a test button.
CommandResult test_xp_command(engine_api::World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto amount = args.parse<std::uint32_t>(0, "amount");
    if (!amount) {
        return std::unexpected(amount.error());
    }
    if (!gameplay_api::route_request(world, std::format("progression.test_xp {}", *amount))) {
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
    gameplay_api::write_message(
        world,
        gameplay_api::XpAwarded{.body = body->entity, .amount = *amount, .source = gameplay_api::XpSource::Test});
    return CommandOutcome::proceed();
}

// `assert.progress <entity> <level> <xp>`.
CommandResult assert_progress_command(engine_api::World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(3); !count) {
        return std::unexpected(count.error());
    }
    const auto level = args.parse<std::uint32_t>(1, "level");
    if (!level) {
        return std::unexpected(level.error());
    }
    const auto xp = args.parse<std::uint32_t>(2, "xp");
    if (!xp) {
        return std::unexpected(xp.error());
    }
    const auto progress = progress_of(world, args);
    if (!progress) {
        return std::unexpected(progress.error());
    }
    if (progress->level != *level || progress->xp != *xp) {
        return std::unexpected(
            args.failure(std::format("it is level {} with {} of {} experience, expected level {} with {}",
                                     progress->level, progress->xp, progress->xp_to_next, *level, *xp)));
    }
    return CommandOutcome::proceed();
}

// `assert.class <entity> <class|none>`.
CommandResult assert_class_command(engine_api::World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::string>(1, "class");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto progress = progress_of(world, args);
    if (!progress) {
        return std::unexpected(progress.error());
    }
    const std::string actual = progress->class_id.value_or("none");
    if (actual != *expected) {
        return std::unexpected(args.failure(std::format("its class is {}, expected {}", actual, *expected)));
    }
    return CommandOutcome::proceed();
}

// `assert.stats <entity> <str> <agi> <int> <vit>`: the totals.
CommandResult assert_stats_command(engine_api::World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(5); !count) {
        return std::unexpected(count.error());
    }
    const auto strength = args.parse<std::int32_t>(1, "str");
    if (!strength) {
        return std::unexpected(strength.error());
    }
    const auto agility = args.parse<std::int32_t>(2, "agi");
    if (!agility) {
        return std::unexpected(agility.error());
    }
    const auto intelligence = args.parse<std::int32_t>(3, "int");
    if (!intelligence) {
        return std::unexpected(intelligence.error());
    }
    const auto vitality = args.parse<std::int32_t>(4, "vit");
    if (!vitality) {
        return std::unexpected(vitality.error());
    }
    const gameplay_api::Stats expected(*strength, *agility, *intelligence, *vitality);
    const auto body = entity_at(world, args);
    if (!body) {
        return std::unexpected(body.error());
    }
    const auto* stats = world.try_get<const gameplay_api::CharacterStats>(*body);
    if (stats == nullptr) {
        return std::unexpected(args.failure("it has no stats yet"));
    }
    if (!(stats->stats == expected)) {
        return std::unexpected(
            args.failure(std::format("its stats are {}, expected {}", stats->stats.describe(), expected.describe())));
    }
    return CommandOutcome::proceed();
}

// `assert.knows <entity> <ability>`.
CommandResult assert_knows_command(engine_api::World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto ability = args.parse<std::string>(1, "ability");
    if (!ability) {
        return std::unexpected(ability.error());
    }
    const auto body = entity_at(world, args);
    if (!body) {
        return std::unexpected(body.error());
    }
    const auto* known = world.try_get<const gameplay_api::KnownAbilities>(*body);
    const std::vector<std::string> abilities = known != nullptr ? known->abilities : std::vector<std::string>{};
    if (std::ranges::find(abilities, *ability) == abilities.end()) {
        return std::unexpected(args.failure(std::format("it does not know `{}`; it knows: {}", *ability,
                                                        abilities.empty() ? "nothing" : joined(abilities))));
    }
    return CommandOutcome::proceed();
}

}  // namespace retreat::modules_progression
