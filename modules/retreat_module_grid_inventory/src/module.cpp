#include "retreat_module_grid_inventory/module.hpp"

#include <expected>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/schedule.hpp"

namespace retreat::modules_grid_inventory {

namespace {

using engine_api::CommandArgs;
using engine_api::CommandOutcome;
using engine_api::CommandResult;
using engine_api::World;

// Every playing character has its bag; bags of characters that left go; privacy follows takeovers.
void keep_bags(World& world) {
    const GridInventoryConfig config = world.resource<GridInventoryConfig>();
    gameplay_api::keep_character_containers(
        world, gameplay_api::ContainerKind::Bag,
        [&config](const gameplay_api::PlayingCharacter& playing) { return bag_container(config, playing.id); });
    gameplay_api::sync_item_privacy(world);
}

// `bag.put <uid> <x> <y> <0|1>`.
CommandResult put_command(World& world, const CommandArgs& args) {
    return gameplay_api::put_request(world, args, "bag.put", gameplay_api::ContainerKind::Bag);
}

// The transaction of a split, or why not.
std::expected<gameplay_api::ItemTransaction, std::string> split(World& world,
                                                                const gameplay_api::CharacterId& character,
                                                                gameplay_api::ItemUid uid, std::uint32_t amount) {
    const gameplay_api::ContainerId bag = gameplay_api::container_id(gameplay_api::ContainerKind::Bag, character);
    const auto found = gameplay_api::placed_item(world, uid);
    if (!found || found->place.container != bag) {
        return std::unexpected("that item is not in your bag");
    }
    gameplay_api::PlacedItem stack = *found;
    if (amount == 0 || amount >= stack.item.quantity) {
        return std::unexpected(std::format("split 1 to {} off a stack of {}",
                                           stack.item.quantity > 0 ? stack.item.quantity - 1 : 0, stack.item.quantity));
    }
    const GridInventoryConfig config = world.resource<GridInventoryConfig>();
    const auto items = gameplay_api::container_items(world, bag);
    const auto spot = gameplay_api::first_free_spot(config.columns, config.rows, items, stack.item.size);
    if (!spot) {
        return std::unexpected("the bag has no room for another stack");
    }
    const auto new_uids = gameplay_api::allocate_item_uids(world, 1);
    if (!new_uids) {
        return std::unexpected(new_uids.error().message);
    }
    gameplay_api::PlacedItem rest = stack;
    rest.item.quantity -= amount;
    gameplay_api::PlacedItem split_off = std::move(stack);
    split_off.item.uid = (*new_uids)[0];
    split_off.item.quantity = amount;
    split_off.place.x = spot->at.x;
    split_off.place.y = spot->at.y;
    split_off.place.rotated = spot->rotated;
    gameplay_api::ItemTransaction transaction;
    transaction.put = {std::move(rest), std::move(split_off)};
    return transaction;
}

// `bag.split <uid> <amount>`: takes `amount` off a stack in the bag into a new stack.
CommandResult split_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto uid = args.parse<std::uint64_t>(0, "item uid");
    const auto amount = args.parse<std::uint32_t>(1, "amount");
    if (!uid) {
        return std::unexpected(uid.error());
    }
    if (!amount) {
        return std::unexpected(amount.error());
    }
    if (!gameplay_api::route_request(world, std::format("bag.split {} {}", *uid, *amount))) {
        return CommandOutcome::proceed();
    }
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto playing = gameplay_api::playing_body(world, *player);
    if (!playing) {
        return gameplay_api::refused(world, args, "you are not playing a character");
    }
    auto transaction = split(world, playing->character.id, gameplay_api::ItemUid{.value = *uid}, *amount);
    std::string why;
    if (!transaction) {
        why = transaction.error();
    } else if (const auto applied = gameplay_api::apply_item_transaction(world, *player, std::move(*transaction));
               !applied) {
        why = applied.error().message;
    }
    if (!why.empty()) {
        gameplay_api::show_item_notice(world, playing->entity, why);
    }
    return CommandOutcome::proceed();
}

// The items of this machine's player's bag (as this machine sees them).
std::expected<std::vector<gameplay_api::PlacedItem>, engine_api::CommandError> own_bag_items(World& world,
                                                                                             const CommandArgs& args) {
    auto player = gameplay_api::local_player_id(world.resource<engine_api::NetLocalClient>(),
                                                world.resource<gameplay_api::SoloPlayer>());
    if (!player) {
        const auto sender = gameplay_api::actor(world, args);
        if (!sender) {
            return std::unexpected(sender.error());
        }
        player = *sender;
    }
    const auto playing = gameplay_api::playing_body(world, *player);
    if (!playing) {
        return std::unexpected(args.failure("this machine's player is not playing a character"));
    }
    return gameplay_api::container_items(
        world, gameplay_api::container_id(gameplay_api::ContainerKind::Bag, playing->character.id));
}

// `assert.bag_items <count>`.
CommandResult assert_items_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::uint32_t>(0, "count");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto items = own_bag_items(world, args);
    if (!items) {
        return std::unexpected(items.error());
    }
    if (items->size() == *expected) {
        return CommandOutcome::proceed();
    }
    std::string bases = "[";
    for (const auto& placed : *items) {
        bases += (bases.size() > 1 ? ", \"" : "\"") + placed.item.base + "\"";
    }
    bases += "]";
    return std::unexpected(
        args.failure(std::format("the bag holds {} items {}, expected {}", items->size(), bases, *expected)));
}

// `assert.bag_quantity <base> <total>`: the stacks of `base` in the bag add up to `total`.
CommandResult assert_quantity_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto base = args.parse<std::string>(0, "base");
    const auto expected = args.parse<std::uint32_t>(1, "total");
    if (!base) {
        return std::unexpected(base.error());
    }
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto items = own_bag_items(world, args);
    if (!items) {
        return std::unexpected(items.error());
    }
    std::uint32_t total = 0;
    for (const auto& placed : *items) {
        if (placed.item.base == *base) {
            total += placed.item.quantity;
        }
    }
    if (total == *expected) {
        return CommandOutcome::proceed();
    }
    return std::unexpected(args.failure(std::format("the bag holds {} {}, expected {}", total, *base, *expected)));
}

}  // namespace

gameplay_api::ItemContainer bag_container(const GridInventoryConfig& config,
                                          const gameplay_api::CharacterId& character) {
    return gameplay_api::ItemContainer{.id = gameplay_api::container_id(gameplay_api::ContainerKind::Bag, character),
                                       .kind = gameplay_api::ContainerKind::Bag,
                                       .title = "Bag",
                                       .layout = gameplay_api::ContainerLayout::grid(config.columns, config.rows, 0),
                                       .character = character,
                                       .only_in_safe_area = false,
                                       .drop_command = "bag.put",
                                       .record_owner = gameplay_api::character_record_owner(character),
                                       .record_part = std::string(bag_record_part)};
}

void install_grid_inventory(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    const GridInventoryConfig config = app.world().init_resource<GridInventoryConfig>();
    if (config.columns == 0 || config.rows == 0) {
        throw engine_api::FatalError("invalid GridInventoryConfig: the bag needs at least one column and one row");
    }
    engine_api::register_command(app, "bag.put", "bag.put <uid> <x> <y> <0|1>", &put_command);
    engine_api::allow_client_command(app, "bag.put");
    engine_api::register_command(app, "bag.split", "bag.split <uid> <amount>", &split_command);
    engine_api::allow_client_command(app, "bag.split");
    engine_api::register_command(app, "assert.bag_items", "assert.bag_items <count>", &assert_items_command);
    engine_api::register_command(app, "assert.bag_quantity", "assert.bag_quantity <base> <total>",
                                 &assert_quantity_command);
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("grid_inventory.keep_bags", &keep_bags, {}, {},
                                           {std::string(gameplay_api::gameplay_items_set)}));
}

}  // namespace retreat::modules_grid_inventory
