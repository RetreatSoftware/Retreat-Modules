#include "retreat_module_wallet/module.hpp"

#include <algorithm>
#include <cstdint>
#include <expected>
#include <format>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/economy.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_gameplay_api/wallet.hpp"

namespace retreat::modules_wallet {

namespace {

using engine_api::CommandArgs;
using engine_api::CommandOutcome;
using engine_api::CommandResult;
using engine_api::Entity;
using engine_api::World;
using gameplay_api::AccountId;
using gameplay_api::ContainerKind;
using gameplay_api::PlayerId;
using gameplay_api::PlayingCharacter;

// The ticks seen so far, to read the shown balances every `refresh_seconds` (a resource of this module: C++ has no
// `Local`). Only advanced where the game is decided.
struct WalletTicks {
    std::uint64_t ticks = 0;
};

// The contract has no logger; stderr, as in the contract's own sources.
void log_error(const std::string& message) {
    std::cerr << "error: " << message << '\n';
}

[[nodiscard]] bool is_live(World& world, Entity entity) {
    return !world.has<engine_api::RetiredEntity>(entity) && !world.has<engine_api::RemoveNetEntity>(entity);
}

// The saved balance of an account now and the record it came from.
std::expected<gameplay_api::BalanceRead, std::string> saved_balance(World& world, const AccountId& account) {
    auto read = gameplay_api::read_balance(world, account);
    if (!read) {
        return std::unexpected(read.error().message);
    }
    return *read;
}

// Sets the shown balance of wallet entity `entity` to `account`'s saved balance.
void show_saved_balance(World& world, Entity entity, const AccountId& account) {
    const auto saved = saved_balance(world, account);
    if (!saved) {
        log_error(std::format("the balance of {} cannot be read: {}", account.value, saved.error()));
        return;
    }
    auto* wallet = world.try_get<gameplay_api::Wallet>(entity);
    if (wallet != nullptr && wallet->balance != saved->balance) {
        wallet->balance = saved->balance;
    }
}

// Every playing character has its wallet entity; wallets of characters that left go; shown balances are read again
// now and then (other worlds).
void keep_wallets(World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    const std::uint32_t every = std::max<std::uint32_t>(
        1, gameplay_api::ticks_from_seconds(world.resource<WalletConfig>().refresh_seconds,
                                            world.resource<engine_api::FixedTime>().timestep_ns()));
    auto& counter = world.resource<WalletTicks>();
    counter.ticks += 1;
    const bool refresh = counter.ticks % every == 0;
    const std::vector<gameplay_api::PlayerCharacter> playing = gameplay_api::playing_characters(world);
    // The wallets by name, read once (not a scan of every entity per player: the 32-bot load run).
    std::map<std::string, Entity> wallets;
    for (const Entity entity : world.holders_of<gameplay_api::Wallet>()) {
        if (!is_live(world, entity)) {
            continue;
        }
        const auto& wallet = world.get<const gameplay_api::Wallet>(entity);
        const bool plays = std::ranges::any_of(
            playing, [&wallet](const gameplay_api::PlayerCharacter& p) { return p.character.id == wallet.character; });
        if (!plays) {
            world.add<engine_api::RemoveNetEntity>(entity);
            continue;
        }
        wallets[std::string(world.name_of(entity).value_or(""))] = entity;
    }
    for (const gameplay_api::PlayerCharacter& player : playing) {
        const std::string name = gameplay_api::wallet_entity_name(player.character.id);
        if (const auto found = wallets.find(name); found != wallets.end()) {
            if (refresh) {
                show_saved_balance(world, found->second, player.character.account);
            }
            continue;
        }
        const auto saved = saved_balance(world, player.character.account);
        if (!saved) {
            log_error(std::format("wallet of {} cannot be read: {}", player.character.id.value, saved.error()));
            continue;
        }
        // Not spawn_named: a retired wallet of a quick re-login may still hold the name.
        const engine_api::Entity wallet_entity = world.spawn();
        if (!world.set_name(wallet_entity, name)) {
            log_error(std::format("wallet {} cannot be made: the name is taken", name));
            world.despawn(wallet_entity);
            continue;
        }
        world.add<gameplay_api::Wallet>(
            wallet_entity, gameplay_api::Wallet{.character = player.character.id, .balance = saved->balance});
        world.add<engine_api::NetPrivateTo>(wallet_entity, engine_api::NetPrivateTo{.client_id = player.player.value});
    }
    gameplay_api::sync_item_privacy(world);
}

struct AtDeposit {
    PlayingCharacter playing;
    Entity wallet{};
    PlayerId player;
};

// The actor's character and wallet entity when it stands at a deposit spot in a safe area, or why not.
std::expected<AtDeposit, std::string> at_deposit(World& world, const CommandArgs& args) {
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error().message);
    }
    const auto body = gameplay_api::playing_body(world, *player);
    if (!body) {
        return std::unexpected("you are not playing a character");
    }
    const auto* transform = world.try_get<const engine_api::Transform>(body->entity);
    if (transform == nullptr) {
        return std::unexpected("you have no place in the world");
    }
    const auto feet = world.resource<gameplay_api::CharacterSize>().feet(transform->translation);
    if (!gameplay_api::in_safe_area(world, body->entity) ||
        !world.resource<gameplay_api::ServiceSpots>().near(deposit_spot_kind, feet)) {
        return std::unexpected("walk up to the gold deposit in the city");
    }
    const auto wallet = gameplay_api::named_entity(world, gameplay_api::wallet_entity_name(body->character.id));
    if (!wallet) {
        return std::unexpected("your balance is not ready yet");
    }
    return AtDeposit{.playing = body->character, .wallet = *wallet, .player = *player};
}

// Answers a request's result: a refusal becomes the player's notice.
CommandResult answer(World& world, const CommandArgs& args, const std::expected<void, std::string>& result) {
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto body = gameplay_api::playing_body(world, *player);
    if (result) {
        if (body) {
            gameplay_api::clear_item_notice(world, body->entity);
        }
        return CommandOutcome::proceed();
    }
    // A refusal is the player's notice (not an error); without a character there is no one to tell, which a script
    // should hear about.
    if (!body) {
        return gameplay_api::refused(world, args, result.error());
    }
    gameplay_api::show_item_notice(world, body->entity, result.error());
    return CommandOutcome::proceed();
}

std::expected<void, std::string> deposit(World& world, const CommandArgs& args) {
    const auto here = at_deposit(world, args);
    if (!here) {
        return std::unexpected(here.error());
    }
    const std::string gold = world.resource<WalletConfig>().gold_base;
    std::vector<gameplay_api::ItemUid> stacks;
    std::uint64_t amount = 0;
    for (const auto& placed :
         gameplay_api::container_items(world, gameplay_api::container_id(ContainerKind::Bag, here->playing.id))) {
        if (placed.item.base == gold) {
            stacks.push_back(placed.item.uid);
            amount += placed.item.quantity;
        }
    }
    if (amount == 0) {
        return std::unexpected("you carry no gold");
    }
    // The balance as saved now (another world may have changed it since it was shown).
    const auto now = saved_balance(world, here->playing.account);
    if (!now) {
        return std::unexpected(now.error());
    }
    const std::uint64_t balance = now->balance + amount;
    gameplay_api::ItemTransaction transaction;
    transaction.remove = std::move(stacks);
    transaction.records = gameplay_api::balance_change(here->playing.account, now->record, balance);
    const auto result = gameplay_api::apply_item_transaction(world, here->player, std::move(transaction));
    if (!result) {
        show_saved_balance(world, here->wallet, here->playing.account);
        return std::unexpected(result.error().message);
    }
    world.get<gameplay_api::Wallet>(here->wallet).balance = balance;
    return {};
}

// `wallet.deposit`: all carried gold into the balance.
CommandResult deposit_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    if (!gameplay_api::route_request(world, "wallet.deposit")) {
        return CommandOutcome::proceed();
    }
    return answer(world, args, deposit(world, args));
}

std::expected<void, std::string> withdraw(World& world, const CommandArgs& args, std::uint32_t amount) {
    if (amount == 0) {
        return std::unexpected("withdraw at least 1 gold");
    }
    const auto here = at_deposit(world, args);
    if (!here) {
        return std::unexpected(here.error());
    }
    const auto saved = saved_balance(world, here->playing.account);
    if (!saved) {
        return std::unexpected(saved.error());
    }
    if (amount > saved->balance) {
        return std::unexpected(std::format("your balance is only {} gold", saved->balance));
    }
    const std::uint64_t left = saved->balance - amount;
    const auto result = gameplay_api::add_to_container(
        world, here->player, gameplay_api::container_id(ContainerKind::Bag, here->playing.id),
        gameplay_api::NewItems{
            .unique = {},
            .stack = gameplay_api::StackAmount{.base = world.resource<WalletConfig>().gold_base, .quantity = amount}},
        gameplay_api::balance_change(here->playing.account, saved->record, left));
    if (!result) {
        show_saved_balance(world, here->wallet, here->playing.account);
        return std::unexpected(result.error().message);
    }
    world.get<gameplay_api::Wallet>(here->wallet).balance = left;
    return {};
}

// `wallet.withdraw <amount>`: gold from the balance into the bag.
CommandResult withdraw_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto amount = args.parse<std::uint32_t>(0, "amount");
    if (!amount) {
        return std::unexpected(amount.error());
    }
    if (!gameplay_api::route_request(world, std::format("wallet.withdraw {}", *amount))) {
        return CommandOutcome::proceed();
    }
    return answer(world, args, withdraw(world, args, *amount));
}

struct OwnWallet {
    Entity body{};
    std::optional<gameplay_api::Wallet> wallet;
};

// The wallet of this machine's player.
std::optional<OwnWallet> own_wallet(World& world) {
    const auto player = gameplay_api::local_player_id(world.resource<engine_api::NetLocalClient>(),
                                                      world.resource<gameplay_api::SoloPlayer>());
    if (!player) {
        return std::nullopt;
    }
    const auto body = gameplay_api::playing_body(world, *player);
    if (!body) {
        return std::nullopt;
    }
    OwnWallet own{.body = body->entity, .wallet = std::nullopt};
    if (const auto entity = gameplay_api::named_entity(world, gameplay_api::wallet_entity_name(body->character.id))) {
        if (const auto* wallet = world.try_get<const gameplay_api::Wallet>(*entity)) {
            own.wallet = *wallet;
        }
    }
    return own;
}

// `assert.wallet_balance <amount>` (this machine's player).
CommandResult assert_balance_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::uint64_t>(0, "amount");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto own = own_wallet(world);
    if (!own || !own->wallet) {
        return std::unexpected(args.failure("this machine's player has no balance (not playing, or not yet sent)"));
    }
    if (own->wallet->balance == *expected) {
        return CommandOutcome::proceed();
    }
    return std::unexpected(
        args.failure(std::format("the balance is {}, expected {}", own->wallet->balance, *expected)));
}

// Shows the panel while this machine's character stands at a deposit spot.
void show_panel_at_deposit(World& world) {
    bool visible = false;
    if (const auto own = own_wallet(world)) {
        if (const auto* transform = world.try_get<const engine_api::Transform>(own->body)) {
            visible = world.resource<gameplay_api::ServiceSpots>().near(
                deposit_spot_kind, world.resource<gameplay_api::CharacterSize>().feet(transform->translation));
        }
    }
    auto& panels = world.resource<engine_api::UiPanels>();
    if (panels.is_visible(panel_id) != visible) {
        const auto set = panels.set_visible(panel_id, visible);
        if (!set) {
            throw engine_api::FatalError(set.error());
        }
    }
}

}  // namespace

engine_store::RecordKey wallet_key(const gameplay_api::AccountId& account) {
    return gameplay_api::balance_key(account);
}

void install_wallet(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    app.world().init_resource<WalletConfig>();
    app.world().init_resource<WalletTicks>();
    engine_api::register_command(app, "wallet.deposit", "wallet.deposit", &deposit_command);
    engine_api::allow_client_command(app, "wallet.deposit");
    engine_api::register_command(app, "wallet.withdraw", "wallet.withdraw <amount>", &withdraw_command);
    engine_api::allow_client_command(app, "wallet.withdraw");
    engine_api::register_command(app, "assert.wallet_balance", "assert.wallet_balance <amount>",
                                 &assert_balance_command);
    engine_api::register_panel(
        app, {.id = panel_id,
              .title = "Gold deposit",
              .anchor = engine_api::PanelAnchor::TopRight,
              .direction = engine_api::PanelDirection::Column,
              .entries = {{.id = "deposit", .label = "Deposit all gold", .command_line = "wallet.deposit"}},
              .visible = false});
    engine_api::register_text_fields(app, panel_id,
                                     {{.id = "withdraw",
                                       .placeholder = "Withdraw amount",
                                       .max_chars = 9,
                                       .submit_command = "wallet.withdraw",
                                       .clear_on_submit = true,
                                       .empty_submit_line = std::nullopt}});
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("wallet.keep_wallets", &keep_wallets, {}, {},
                                           {std::string(gameplay_api::gameplay_items_set)}));
    app.add_system(engine_api::Schedule::Update, engine_api::system_desc("wallet.show_panel", &show_panel_at_deposit));
}

}  // namespace retreat::modules_wallet
