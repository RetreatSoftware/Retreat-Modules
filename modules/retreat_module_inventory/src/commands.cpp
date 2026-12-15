// `inventory.*` and `assert.inventory` (port of commands.rs). Clients may send `inventory.use`.
#include <cstdint>
#include <expected>
#include <format>
#include <string>

#include "internal.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/match_state.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_module_inventory/state.hpp"

namespace retreat::modules_inventory {

namespace {

using gameplay_api::ItemId;
using gameplay_api::PlayerId;

bool match_allows_combat(engine_api::World& world) {
    bool allowed = true;
    world.for_each_named_in_name_order<const gameplay_api::MatchState>(
        [&](engine_api::Entity entity, const gameplay_api::MatchState& match) {
            allowed = allowed && (world.has<engine_api::RetiredEntity>(entity) || match.allows_combat());
        });
    return allowed;
}

}  // namespace

// For checks and servers.
engine_api::CommandResult grant_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto counted = args.expect_count(3); !counted) {
        return std::unexpected(counted.error());
    }
    const auto player = args.parse<std::uint32_t>(0, "player");
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto item = args.parse<std::string>(1, "item");
    if (!item) {
        return std::unexpected(item.error());
    }
    const auto count = args.parse<std::uint32_t>(2, "count");
    if (!count) {
        return std::unexpected(count.error());
    }
    if (world.resource<gameplay_api::ItemCatalog>().get(ItemId{.value = *item}) == nullptr) {
        return std::unexpected(args.failure(std::format("there is no item `{}`", *item)));
    }
    if (!gameplay_api::character_of(world, PlayerId{.value = *player})) {
        return std::unexpected(args.failure(std::format("there is no player {}", *player)));
    }
    gameplay_api::write_message(
        world, gameplay_api::GrantRequested{.player = {.value = *player}, .item = {.value = *item}, .count = *count});
    return engine_api::CommandOutcome::proceed();
}

engine_api::CommandResult use_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto counted = args.expect_count(1); !counted) {
        return std::unexpected(counted.error());
    }
    const auto name = args.parse<std::string>(0, "item");
    if (!name) {
        return std::unexpected(name.error());
    }
    const ItemId item{.value = *name};
    const gameplay_api::ItemDefinition* definition = world.resource<gameplay_api::ItemCatalog>().get(item);
    if (definition == nullptr) {
        return std::unexpected(args.failure(std::format("there is no item `{}`", *name)));
    }
    if (definition->kind.kind != gameplay_api::ItemKind::Kind::Heal) {
        return std::unexpected(args.failure(std::format("`{}` is not an item to use", *name)));
    }
    const std::uint32_t amount = definition->kind.hit_points;
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto character = gameplay_api::character_of(world, *player);
    if (!character) {
        return gameplay_api::refused(world, args, "the player has no character");
    }
    if (!match_allows_combat(world)) {
        return gameplay_api::refused(world, args, "the match is over");
    }
    const auto* health = world.try_get<const gameplay_api::Health>(*character);
    if (health == nullptr || !health->is_alive() || health->current() >= health->max()) {
        return gameplay_api::refused(world, args, "the player has nothing to heal");
    }
    auto* inventory = world.try_get<gameplay_api::Inventory>(*character);
    if (inventory == nullptr) {
        return gameplay_api::refused(world, args, "the player has no inventory yet");
    }
    if (inventory->count(item) == 0) {
        return gameplay_api::refused(world, args, "the player does not carry this item");
    }
    inventory->take(item, 1);
    if (auto* uses = world.try_get<ItemUses>(*character)) {
        uses->count += 1;
    }
    gameplay_api::write_message(world, gameplay_api::HealRequested{.player = *player, .amount = amount});
    return engine_api::CommandOutcome::proceed();
}

engine_api::CommandResult assert_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto counted = args.expect_count(3); !counted) {
        return std::unexpected(counted.error());
    }
    const auto player = args.parse<std::uint32_t>(0, "player");
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto item = args.parse<std::string>(1, "item");
    if (!item) {
        return std::unexpected(item.error());
    }
    const auto expected = args.parse<std::uint32_t>(2, "count");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto character = gameplay_api::character_of(world, PlayerId{.value = *player});
    const auto* inventory = character ? world.try_get<const gameplay_api::Inventory>(*character) : nullptr;
    if (inventory == nullptr) {
        return std::unexpected(args.failure(std::format("player {} has no inventory", *player)));
    }
    const std::uint32_t count = inventory->count(ItemId{.value = *item});
    if (count != *expected) {
        return std::unexpected(
            args.failure(std::format("player {} carries {} of `{}`, expected {}", *player, count, *item, *expected)));
    }
    return engine_api::CommandOutcome::proceed();
}

}  // namespace retreat::modules_inventory
