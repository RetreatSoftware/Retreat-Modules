#include "retreat_module_town_chest/module.hpp"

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
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/economy.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_gameplay_api/wallet.hpp"

namespace retreat::modules_town_chest {

namespace {

using engine_api::CommandArgs;
using engine_api::CommandOutcome;
using engine_api::CommandResult;
using engine_api::Entity;
using engine_api::World;
using gameplay_api::ContainerId;
using gameplay_api::ContainerKind;
using gameplay_api::ItemContainer;

// The ticks seen so far, to read open chests every `refresh_seconds` (a resource of this module: C++ has no `Local`).
// Only advanced where the game is decided.
struct ChestTicks {
    std::uint64_t ticks = 0;
};

// The contract has no logger; stderr, as in the contract's own sources.
void log_error(const std::string& message) {
    std::cerr << "error: " << message << '\n';
}

[[nodiscard]] bool is_live(World& world, Entity entity) {
    return !world.has<engine_api::RetiredEntity>(entity) && !world.has<engine_api::RemoveNetEntity>(entity);
}

// Whether `body` may use a chest now: in a safe area and within reach of a chest spot.
bool at_chest(World& world, Entity body) {
    const auto* transform = world.try_get<const engine_api::Transform>(body);
    if (transform == nullptr) {
        return false;
    }
    const auto feet = world.resource<gameplay_api::CharacterSize>().feet(transform->translation);
    return gameplay_api::in_safe_area(world, body) &&
           world.resource<gameplay_api::ServiceSpots>().near(chest_spot_kind, feet);
}

// Opens or closes as the rules say, reads open chests again now and then (other worlds), and grows or shrinks open
// chests' rows.
void keep_chests(World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    gameplay_api::close_orphan_containers(world, ContainerKind::Chest);
    const TownChestConfig config = world.resource<TownChestConfig>();
    const std::uint32_t every =
        std::max<std::uint32_t>(1, gameplay_api::ticks_from_seconds(
                                       config.refresh_seconds, world.resource<engine_api::FixedTime>().timestep_ns()));
    auto& counter = world.resource<ChestTicks>();
    counter.ticks += 1;
    const bool refresh = counter.ticks % every == 0;
    // The open chests, read once (not a scan of every entity per player: the 32-bot load run).
    std::map<ContainerId, Entity> open;
    for (const Entity entity : world.holders_of<ItemContainer>()) {
        if (is_live(world, entity)) {
            const auto& container = world.get<const ItemContainer>(entity);
            if (container.kind == ContainerKind::Chest) {
                open[container.id] = entity;
            }
        }
    }
    for (const gameplay_api::PlayerCharacter& player : gameplay_api::playing_characters(world)) {
        const ContainerId id = gameplay_api::container_id(ContainerKind::Chest, player.character.id);
        const auto found = open.find(id);
        if (found == open.end()) {
            continue;
        }
        const auto body = gameplay_api::playing_body(world, player.player);
        if (!body) {
            continue;
        }
        if (!at_chest(world, body->entity)) {
            gameplay_api::remove_container(world, id);
            continue;
        }
        if (refresh) {
            if (const auto refreshed = gameplay_api::refresh_container_from_record(world, id); !refreshed) {
                log_error(std::format("the town chest of {} cannot be read again: {}", player.character.account.value,
                                      refreshed.error().message));
            }
        }
        const std::uint32_t rows = chest_rows(config, gameplay_api::container_items(world, id));
        const ItemContainer wanted = chest_container(config, player.character, rows);
        auto& shown = world.get<ItemContainer>(found->second);
        if (shown != wanted) {
            shown = wanted;
        }
    }
    gameplay_api::sync_item_privacy(world);
}

// The character for whom this machine already shows the same chest record as `chest`, if any (one item must never be
// in the world twice). A closed chest stays a while as a removed or retired entity; it does not count.
std::optional<std::string> open_elsewhere_here(World& world, const ItemContainer& chest) {
    if (!world.has_resource<engine_store::RecordStore>()) {
        return std::nullopt;
    }
    const engine_store::RecordKey key = gameplay_api::container_key(chest);
    std::optional<std::string> other;
    world.for_each_named_in_name_order<const ItemContainer>([&](Entity entity, const ItemContainer& container) {
        if (!other && is_live(world, entity) && container.kind == ContainerKind::Chest && container.id != chest.id &&
            gameplay_api::container_key(container) == key) {
            other = container.character.value;
        }
    });
    return other;
}

// `chest.open`.
CommandResult open_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    if (!gameplay_api::route_request(world, "chest.open")) {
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
    const ContainerId id = gameplay_api::container_id(ContainerKind::Chest, playing->character.id);
    if (gameplay_api::container_entity(world, id)) {
        return CommandOutcome::proceed();
    }
    if (!at_chest(world, playing->entity)) {
        gameplay_api::show_item_notice(world, playing->entity, "walk up to a town chest in the city to open it");
        return CommandOutcome::proceed();
    }
    const TownChestConfig config = world.resource<TownChestConfig>();
    const ItemContainer probe = chest_container(config, playing->character, config.min_rows);
    if (const auto other = open_elsewhere_here(world, probe)) {
        gameplay_api::show_item_notice(world, playing->entity,
                                       std::format("your town chest is open for {}; close it there first", *other));
        return CommandOutcome::proceed();
    }
    auto read = gameplay_api::read_container(world, probe);
    if (!read) {
        log_error(
            std::format("town chest of {} cannot be read: {}", playing->character.id.value, read.error().message));
        gameplay_api::show_item_notice(world, playing->entity,
                                       "the chest cannot be opened now (its record cannot be read)");
        return CommandOutcome::proceed();
    }
    const std::uint32_t rows = chest_rows(config, read->items);
    gameplay_api::spawn_container(world, chest_container(config, playing->character, rows), *player, read->record);
    for (gameplay_api::PlacedItem& placed : read->items) {
        gameplay_api::spawn_item(world, std::move(placed), *player);
    }
    return CommandOutcome::proceed();
}

// `chest.close`.
CommandResult close_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    if (!gameplay_api::route_request(world, "chest.close")) {
        return CommandOutcome::proceed();
    }
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    if (const auto playing = gameplay_api::playing_body(world, *player)) {
        gameplay_api::remove_container(world, gameplay_api::container_id(ContainerKind::Chest, playing->character.id));
    }
    return CommandOutcome::proceed();
}

// `chest.put <uid> <x> <y> <0|1>`.
CommandResult put_command(World& world, const CommandArgs& args) {
    return gameplay_api::put_request(world, args, "chest.put", ContainerKind::Chest);
}

struct OwnChest {
    Entity body{};
    ContainerId id;
};

// The chest id of this machine's player, if it plays.
std::optional<OwnChest> own_chest(World& world) {
    const auto player = gameplay_api::local_player_id(world.resource<engine_api::NetLocalClient>(),
                                                      world.resource<gameplay_api::SoloPlayer>());
    if (!player) {
        return std::nullopt;
    }
    const auto playing = gameplay_api::playing_body(world, *player);
    if (!playing) {
        return std::nullopt;
    }
    return OwnChest{.body = playing->entity,
                    .id = gameplay_api::container_id(ContainerKind::Chest, playing->character.id)};
}

CommandResult assert_open_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    const auto own = own_chest(world);
    if (!own) {
        return std::unexpected(args.failure("this machine's player is not playing"));
    }
    if (gameplay_api::container_entity(world, own->id)) {
        return CommandOutcome::proceed();
    }
    return std::unexpected(args.failure("the town chest is closed"));
}

CommandResult assert_closed_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    const auto own = own_chest(world);
    if (!own) {
        return std::unexpected(args.failure("this machine's player is not playing"));
    }
    if (!gameplay_api::container_entity(world, own->id)) {
        return CommandOutcome::proceed();
    }
    return std::unexpected(args.failure("the town chest is open"));
}

// `assert.chest_items <count>` (the chest must be open).
CommandResult assert_items_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::uint32_t>(0, "count");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto own = own_chest(world);
    if (!own) {
        return std::unexpected(args.failure("this machine's player is not playing"));
    }
    if (!gameplay_api::container_entity(world, own->id)) {
        return std::unexpected(args.failure("the town chest is closed; open it first"));
    }
    const std::size_t count = gameplay_api::container_items(world, own->id).size();
    if (count == *expected) {
        return CommandOutcome::proceed();
    }
    return std::unexpected(args.failure(std::format("the chest holds {} items, expected {}", count, *expected)));
}

// Shows the panel while this machine's character stands at a chest: Open when closed, Close when open.
void show_panel_at_chest(World& world) {
    bool visible = false;
    bool open = false;
    if (const auto own = own_chest(world)) {
        bool near = false;
        if (const auto* transform = world.try_get<const engine_api::Transform>(own->body)) {
            near = world.resource<gameplay_api::ServiceSpots>().near(
                chest_spot_kind, world.resource<gameplay_api::CharacterSize>().feet(transform->translation));
        }
        open = gameplay_api::container_entity(world, own->id).has_value();
        visible = near || open;
    }
    auto& panels = world.resource<engine_api::UiPanels>();
    const auto check = [](const std::expected<void, std::string>& result) {
        if (!result) {
            throw engine_api::FatalError(result.error());
        }
    };
    if (panels.is_visible(panel_id) != visible) {
        check(panels.set_visible(panel_id, visible));
    }
    // Exactly one button: Open while closed, Close while open.
    const std::vector<engine_api::UiButtonEntry> shown_entries = panels.visible_entries(panel_id);
    for (const auto& [entry, wanted] : {std::pair<const char*, bool>{"open", !open}, {"close", open}}) {
        const bool shown =
            std::ranges::any_of(shown_entries, [&entry](const auto& shown_entry) { return shown_entry.id == entry; });
        if (shown != wanted) {
            check(wanted ? panels.show_entry(panel_id, entry) : panels.hide_entry(panel_id, entry));
        }
    }
}

}  // namespace

std::uint32_t chest_rows(const TownChestConfig& config, std::span<const gameplay_api::PlacedItem> items) {
    std::uint32_t lowest = 0;
    for (const gameplay_api::PlacedItem& placed : items) {
        lowest = std::max(lowest, placed.place.y + gameplay_api::placed_size(placed.item.size, placed.place.rotated).y);
    }
    return std::max(lowest + config.spare_rows, config.min_rows);
}

ItemContainer chest_container(const TownChestConfig& config, const gameplay_api::PlayingCharacter& playing,
                              std::uint32_t rows) {
    return ItemContainer{.id = gameplay_api::container_id(ContainerKind::Chest, playing.id),
                         .kind = ContainerKind::Chest,
                         .title = "Town chest",
                         .layout = gameplay_api::ContainerLayout::grid(config.columns, rows, config.visible_rows),
                         .character = playing.id,
                         .only_in_safe_area = true,
                         .drop_command = "chest.put",
                         .record_owner = gameplay_api::account_record_owner(playing.account),
                         .record_part = std::string(chest_record_part)};
}

void install_town_chest(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    const TownChestConfig config = app.world().init_resource<TownChestConfig>();
    if (config.columns == 0 || config.min_rows == 0 || config.visible_rows == 0) {
        throw engine_api::FatalError("invalid TownChestConfig: columns, min_rows and visible_rows must be at least 1");
    }
    app.world().init_resource<ChestTicks>();
    engine_api::register_command(app, "chest.open", "chest.open", &open_command);
    engine_api::allow_client_command(app, "chest.open");
    engine_api::register_command(app, "chest.close", "chest.close", &close_command);
    engine_api::allow_client_command(app, "chest.close");
    engine_api::register_command(app, "chest.put", "chest.put <uid> <x> <y> <0|1>", &put_command);
    engine_api::allow_client_command(app, "chest.put");
    engine_api::register_command(app, "assert.chest_open", "assert.chest_open", &assert_open_command);
    engine_api::register_command(app, "assert.chest_closed", "assert.chest_closed", &assert_closed_command);
    engine_api::register_command(app, "assert.chest_items", "assert.chest_items <count>", &assert_items_command);
    engine_api::register_panel(app,
                               {.id = panel_id,
                                .title = "Town chest",
                                .anchor = engine_api::PanelAnchor::TopRight,
                                .direction = engine_api::PanelDirection::Column,
                                .entries = {{.id = "open", .label = "Open chest", .command_line = "chest.open"},
                                            {.id = "close", .label = "Close chest", .command_line = "chest.close"}},
                                .visible = false});
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("town_chest.keep_chests", &keep_chests, {}, {},
                                           {std::string(gameplay_api::gameplay_items_set)}));
    app.add_system(engine_api::Schedule::Update,
                   engine_api::system_desc("town_chest.show_panel", &show_panel_at_chest));
}

}  // namespace retreat::modules_town_chest
