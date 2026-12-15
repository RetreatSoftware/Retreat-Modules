#include "retreat_module_item_rolls/module.hpp"

#include <expected>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/item_roll.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"

namespace retreat::modules_item_rolls {

namespace {

using engine_api::CommandArgs;
using engine_api::CommandOutcome;
using engine_api::CommandResult;
using engine_api::World;

// The ids of a catalog's entries as Rust's `{:?}` of a list of strings printed them: ["sword", "gold"].
template <class Entries>
std::string quoted_ids(const Entries& entries) {
    std::string text = "[";
    for (const auto& entry : entries) {
        if (text.size() > 1) {
            text += ", ";
        }
        text += '"' + entry.id + '"';
    }
    return text + "]";
}

// Puts `new_items` into the actor's bag, or tells the player why not.
CommandResult give(World& world, const CommandArgs& args, gameplay_api::NewItems new_items) {
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto playing = gameplay_api::playing_body(world, *player);
    if (!playing) {
        return gameplay_api::refused(world, args, "you are not playing a character");
    }
    const gameplay_api::ContainerId bag =
        gameplay_api::container_id(gameplay_api::ContainerKind::Bag, playing->character.id);
    const auto added = gameplay_api::add_to_container(world, *player, bag, std::move(new_items), {});
    if (added) {
        gameplay_api::clear_item_notice(world, playing->entity);
    } else {
        gameplay_api::show_item_notice(world, playing->entity, added.error().message);
    }
    return CommandOutcome::proceed();
}

// `items.grant <base> <rarity> <item level>`.
CommandResult grant_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(3); !count) {
        return std::unexpected(count.error());
    }
    const auto base_id = args.parse<std::string>(0, "base");
    const auto rarity_id = args.parse<std::string>(1, "rarity");
    const auto level = args.parse<std::uint32_t>(2, "item level");
    if (!base_id) {
        return std::unexpected(base_id.error());
    }
    if (!rarity_id) {
        return std::unexpected(rarity_id.error());
    }
    if (!level) {
        return std::unexpected(level.error());
    }
    if (!gameplay_api::route_request(world, std::format("items.grant {} {} {}", *base_id, *rarity_id, *level))) {
        return CommandOutcome::proceed();
    }
    const gameplay_api::GridItemCatalog catalog = world.resource<gameplay_api::GridItemCatalog>();
    const gameplay_api::ItemBase* base = catalog.base(*base_id);
    if (base == nullptr) {
        return std::unexpected(
            args.failure(std::format("unknown item base `{}`; known: {}", *base_id, quoted_ids(catalog.bases))));
    }
    const gameplay_api::ItemRarity* rarity = catalog.rarity(*rarity_id);
    if (rarity == nullptr) {
        return std::unexpected(
            args.failure(std::format("unknown rarity `{}`; known: {}", *rarity_id, quoted_ids(catalog.rarities))));
    }
    gameplay_api::SimulationDice dice(world.resource<engine_api::SimulationRng>());
    gameplay_api::GridItem item = gameplay_api::roll_item(catalog, *base, *rarity, *level, dice);
    return give(world, args, gameplay_api::NewItems{.unique = {std::move(item)}, .stack = std::nullopt});
}

// `items.grant_test <count>`: random items at random item levels.
CommandResult grant_test_command(World& world, const CommandArgs& args) {
    if (const auto expected = args.expect_count(1); !expected) {
        return std::unexpected(expected.error());
    }
    const auto count = args.parse<std::uint32_t>(0, "count");
    if (!count) {
        return std::unexpected(count.error());
    }
    if (*count < 1 || *count > 20) {
        return std::unexpected(args.failure("count must be 1 to 20"));
    }
    if (!gameplay_api::route_request(world, std::format("items.grant_test {}", *count))) {
        return CommandOutcome::proceed();
    }
    const gameplay_api::GridItemCatalog catalog = world.resource<gameplay_api::GridItemCatalog>();
    const std::uint32_t max_level = std::max<std::uint32_t>(world.resource<ItemRollsConfig>().test_max_item_level, 1);
    std::vector<gameplay_api::GridItem> items;
    gameplay_api::SimulationDice dice(world.resource<engine_api::SimulationRng>());
    for (std::uint32_t index = 0; index < *count; ++index) {
        const auto level = static_cast<std::uint32_t>(1 + dice.below(max_level));
        auto item = gameplay_api::roll_random(catalog, level, dice);
        if (!item) {
            return std::unexpected(args.failure("the game's item data has no rollable base"));
        }
        items.push_back(std::move(*item));
    }
    return give(world, args, gameplay_api::NewItems{.unique = std::move(items), .stack = std::nullopt});
}

// `items.grant_gold <amount>`.
CommandResult grant_gold_command(World& world, const CommandArgs& args) {
    if (const auto expected = args.expect_count(1); !expected) {
        return std::unexpected(expected.error());
    }
    const auto amount = args.parse<std::uint32_t>(0, "amount");
    if (!amount) {
        return std::unexpected(amount.error());
    }
    if (*amount == 0) {
        return std::unexpected(args.failure("amount must be at least 1"));
    }
    if (!gameplay_api::route_request(world, std::format("items.grant_gold {}", *amount))) {
        return CommandOutcome::proceed();
    }
    const std::string gold = world.resource<ItemRollsConfig>().gold_base;
    if (world.resource<gameplay_api::GridItemCatalog>().base(gold) == nullptr) {
        return std::unexpected(args.failure(std::format("the game's item data has no gold base `{}`", gold)));
    }
    return give(
        world, args,
        gameplay_api::NewItems{.unique = {}, .stack = gameplay_api::StackAmount{.base = gold, .quantity = *amount}});
}

// Shows the test panel while this machine's player plays a character (and tests are on).
void show_test_panel_while_playing(World& world) {
    bool wanted = false;
    if (world.resource<ItemRollsConfig>().test_commands) {
        const auto player = gameplay_api::local_player_id(world.resource<engine_api::NetLocalClient>(),
                                                          world.resource<gameplay_api::SoloPlayer>());
        wanted = player.has_value() && gameplay_api::playing_body(world, *player).has_value();
    }
    auto& panels = world.resource<engine_api::UiPanels>();
    if (panels.is_visible(test_panel_id) != wanted) {
        const auto set = panels.set_visible(test_panel_id, wanted);
        if (!set) {
            throw engine_api::FatalError(set.error());
        }
    }
}

}  // namespace

void install_item_rolls(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    const ItemRollsConfig config = app.world().init_resource<ItemRollsConfig>();
    engine_api::register_command(app, "items.grant", "items.grant <base> <rarity> <item level>", &grant_command);
    engine_api::register_command(app, "items.grant_test", "items.grant_test <count>", &grant_test_command);
    engine_api::register_command(app, "items.grant_gold", "items.grant_gold <amount>", &grant_gold_command);
    engine_api::register_panel(
        app, {.id = test_panel_id,
              .title = "Test items",
              .anchor = engine_api::PanelAnchor::TopLeft,
              .direction = engine_api::PanelDirection::Column,
              .entries = {{.id = "items", .label = "Get test items", .command_line = "items.grant_test 3"},
                          {.id = "gold", .label = "Get 250 gold", .command_line = "items.grant_gold 250"}},
              .visible = false});
    app.add_system(engine_api::Schedule::Update,
                   engine_api::system_desc("item_rolls.show_test_panel", &show_test_panel_while_playing));
    if (config.test_commands) {
        engine_api::allow_client_command(app, "items.grant");
        engine_api::allow_client_command(app, "items.grant_test");
        engine_api::allow_client_command(app, "items.grant_gold");
    }
}

}  // namespace retreat::modules_item_rolls
