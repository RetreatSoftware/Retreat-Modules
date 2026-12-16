// `loot.*` and the assertions.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/interaction.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::modules_world_loot {

namespace {

namespace api = engine_api;
using gameplay_api::ContainerKind;

// The most rows a loot window grows to.
constexpr std::uint32_t max_rows = 40;

[[nodiscard]] std::expected<void, std::string> open_pile(api::World& world, gameplay_api::PlayerId player,
                                                         api::Entity body,
                                                         const gameplay_api::PlayingCharacter& playing,
                                                         api::Entity pile, const gameplay_api::LootPile& shown) {
    const WorldLootConfig config = world.resource<WorldLootConfig>();
    std::vector<gameplay_api::GridItem> items;
    if (const auto* contents = world.try_get<const gameplay_api::LootPileContents>(pile)) {
        items = contents->items;
    }
    const auto unstored = static_cast<std::uint64_t>(
        std::ranges::count_if(items, [](const gameplay_api::GridItem& item) { return item.uid.value == 0; }));
    if (unstored > 0) {
        const auto uids = gameplay_api::allocate_item_uids(world, unstored);
        if (!uids) {
            return std::unexpected(uids.error().message);
        }
        std::size_t next = 0;
        for (auto& item : items) {
            if (item.uid.value == 0) {
                item.uid = uids->at(next++);
            }
        }
    }
    const auto arranged = gameplay_api::arrange_items(items, config.columns, config.min_rows, max_rows);
    const auto id = gameplay_api::container_id(ContainerKind::Loot, playing.id);
    // A pile kept in a record (a corpse) is saved there; others in the looter's own part.
    std::string record_owner = gameplay_api::character_record_owner(playing.id);
    std::string record_part(loot_record_part);
    if (const auto* record = world.try_get<const gameplay_api::LootPileRecord>(pile)) {
        record_owner = record->key.owner;
        record_part = record->key.part;
    }
    gameplay_api::ItemContainer container{
        .id = id,
        .kind = ContainerKind::Loot,
        .title = shown.title,
        .layout = gameplay_api::ContainerLayout::grid(config.columns, arranged.rows, 0),
        .character = playing.id,
        .only_in_safe_area = false,
        .drop_command = "loot.put",
        .record_owner = std::move(record_owner),
        .record_part = std::move(record_part)};
    auto read = gameplay_api::read_container(world, container);
    if (!read) {
        return std::unexpected(read.error().message);
    }
    const std::string pile_name(world.name_of(pile).value_or(""));
    const api::Entity entity =
        gameplay_api::spawn_container(world, std::move(container), player, std::move(read->record));
    world.add<OpenLootPile>(entity, OpenLootPile{.pile = pile_name});
    gameplay_api::ItemTransaction transaction;
    transaction.put.reserve(arranged.items.size());
    for (const auto& placed : arranged.items) {
        transaction.put.push_back(
            {.item = placed.item,
             .place = {.container = id, .x = placed.at.x, .y = placed.at.y, .rotated = placed.rotated}});
    }
    if (const auto applied = gameplay_api::apply_item_transaction(world, player, std::move(transaction)); !applied) {
        gameplay_api::remove_container(world, id);
        return std::unexpected(applied.error().message);
    }
    if (const auto* current = world.try_get<const gameplay_api::LootPile>(pile)) {
        gameplay_api::LootPile marked = *current;
        marked.opened_by = playing.id;
        world.add<gameplay_api::LootPile>(pile, std::move(marked));
    }
    gameplay_api::write_message(world, gameplay_api::LootPileOpened{.pile = pile, .body = body});
    return {};
}

// The character playing on this machine, with its body.
[[nodiscard]] std::optional<gameplay_api::PlayingBody> own_playing(api::World& world) {
    const auto player = gameplay_api::local_player_id(world.resource<api::NetLocalClient>(),
                                                      world.resource<gameplay_api::SoloPlayer>());
    if (!player) {
        return std::nullopt;
    }
    return gameplay_api::playing_body(world, *player);
}

struct LivePile {
    std::string name;
    std::uint32_t items = 0;
};

[[nodiscard]] std::vector<LivePile> live_piles(api::World& world) {
    std::vector<LivePile> found;
    world.for_each_named_in_name_order<const gameplay_api::LootPile>(
        [&](api::Entity entity, const gameplay_api::LootPile& pile) {
            if (!world.has<api::RetiredEntity>(entity) && !world.has<api::RemoveNetEntity>(entity)) {
                found.push_back({.name = std::string(world.name_of(entity).value_or("")), .items = pile.items});
            }
        });
    return found;
}

[[nodiscard]] api::CommandResult assert_window(api::World& world, const api::CommandArgs& args, bool open) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    const auto playing = own_playing(world);
    if (!playing) {
        return std::unexpected(args.failure("this machine's player is not playing"));
    }
    const auto id = gameplay_api::container_id(ContainerKind::Loot, playing->character.id);
    if (gameplay_api::container_entity(world, id).has_value() != open) {
        return std::unexpected(args.failure(open ? "no loot is open" : "loot is open"));
    }
    return api::CommandOutcome::proceed();
}

}  // namespace

std::optional<api::Entity> pile_in_reach(api::World& world, api::Entity body) {
    if (world.try_get<const api::Transform>(body) == nullptr) {
        return std::nullopt;
    }
    const Vec3 feet = feet_of(world, body);
    std::optional<api::Entity> nearest;
    float best = 0.0F;
    // Name order, so the first of equally near piles wins.
    world.for_each_named_in_name_order<const gameplay_api::LootPile, const api::NetPose>(
        [&](api::Entity entity, const gameplay_api::LootPile& pile, const api::NetPose& pose) {
            if (world.has<api::RetiredEntity>(entity) || world.has<api::RemoveNetEntity>(entity)) {
                return;
            }
            const float dx = pose.translation.x - feet.x;
            const float dz = pose.translation.z - feet.z;
            const float distance = std::sqrt((dx * dx) + (dz * dz));
            if (distance <= pile.reach && (!nearest || distance < best)) {
                nearest = entity;
                best = distance;
            }
        });
    return nearest;
}

void open_now(api::World& world, api::Entity body, api::Entity pile) {
    const auto* player_id = world.try_get<const gameplay_api::PlayerId>(body);
    const auto* character = world.try_get<const gameplay_api::PlayingCharacter>(body);
    const auto* pile_state = world.try_get<const gameplay_api::LootPile>(pile);
    if (player_id == nullptr || character == nullptr || pile_state == nullptr) {
        return;
    }
    const gameplay_api::PlayerId player = *player_id;
    const gameplay_api::PlayingCharacter playing = *character;
    const gameplay_api::LootPile shown = *pile_state;
    if (const auto opened = open_pile(world, player, body, playing, pile, shown); !opened) {
        std::cerr << "error: world_loot: " << playing.id.value << " cannot open " << shown.title << ": "
                  << opened.error() << '\n';
        gameplay_api::show_item_notice(world, body, "that cannot be opened now");
    }
}

// `loot.open`: a player request (see module.hpp).
api::CommandResult open_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    if (!gameplay_api::route_request(world, "loot.open")) {
        return api::CommandOutcome::proceed();
    }
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto playing = gameplay_api::playing_body(world, *player);
    if (!playing) {
        return gameplay_api::refused(world, args, "you are not playing a character");
    }
    const api::Entity body = playing->entity;
    const auto id = gameplay_api::container_id(ContainerKind::Loot, playing->character.id);
    if (gameplay_api::container_entity(world, id)) {
        return api::CommandOutcome::proceed();
    }
    if (const auto* health = world.try_get<const gameplay_api::Health>(body);
        health != nullptr && !health->is_alive()) {
        return api::CommandOutcome::proceed();
    }
    const auto pile = pile_in_reach(world, body);
    if (!pile) {
        gameplay_api::show_item_notice(world, body, "there is nothing to loot here");
        return api::CommandOutcome::proceed();
    }
    // Pressing again while the channel runs cancels it.
    if (const auto* channel = world.try_get<const gameplay_api::Channel>(body);
        channel != nullptr && channel->action == gameplay_api::ChannelAction::OpenLoot) {
        cancel_channel(world, body, "Cancelled");
        return api::CommandOutcome::proceed();
    }
    if (world.get<gameplay_api::LootPile>(*pile).opened_by) {
        gameplay_api::show_item_notice(world, body, "someone else is looting that");
        return api::CommandOutcome::proceed();
    }
    const std::uint32_t ticks = channel_ticks(world, *pile);
    if (ticks == 0) {
        open_now(world, body, *pile);
    } else {
        const Vec3 feet = feet_of(world, body);
        world.add<gameplay_api::Channel>(
            body, gameplay_api::Channel::start(gameplay_api::ChannelAction::OpenLoot, ticks, feet));
    }
    return api::CommandOutcome::proceed();
}

// `loot.close`: a player request.
api::CommandResult close_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    if (!gameplay_api::route_request(world, "loot.close")) {
        return api::CommandOutcome::proceed();
    }
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    if (const auto playing = gameplay_api::playing_body(world, *player)) {
        close_loot(world, gameplay_api::container_id(ContainerKind::Loot, playing->character.id));
    }
    return api::CommandOutcome::proceed();
}

// `loot.use` (key F): closes the open pile, or opens the one in reach. With no pile in reach of this machine's
// character the press says nothing: F is every interaction module's key, so the press was another module's.
api::CommandResult use_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    const auto playing = own_playing(world);
    const bool open = playing && gameplay_api::container_entity(
                                     world, gameplay_api::container_id(ContainerKind::Loot, playing->character.id))
                                     .has_value();
    if (!open && playing && !pile_in_reach(world, playing->entity)) {
        return api::CommandOutcome::proceed();
    }
    // `loot.open` / `loot.close` route themselves (to the server from a client); a handler cannot run another command
    // line, so their handlers are called directly.
    if (open) {
        return close_command(world, api::CommandArgs("loot.close", "loot.close", {}));
    }
    return open_command(world, api::CommandArgs("loot.open", "loot.open", {}));
}

// `loot.put <uid> <x> <y> <0|1>`: a drop on the loot window.
api::CommandResult put_command(api::World& world, const api::CommandArgs& args) {
    return gameplay_api::put_request(world, args, "loot.put", ContainerKind::Loot);
}

api::CommandResult assert_open_command(api::World& world, const api::CommandArgs& args) {
    return assert_window(world, args, true);
}

api::CommandResult assert_closed_command(api::World& world, const api::CommandArgs& args) {
    return assert_window(world, args, false);
}

// `assert.loot_piles <count>`.
api::CommandResult assert_piles_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::uint32_t>(0, "count");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto piles = live_piles(world);
    if (piles.size() != *expected) {
        std::string names;
        for (const auto& pile : piles) {
            names += (names.empty() ? "" : ", ") + pile.name;
        }
        return std::unexpected(args.failure(std::to_string(piles.size()) + " piles (" + names + "), expected " +
                                            std::to_string(*expected)));
    }
    return api::CommandOutcome::proceed();
}

// `assert.loot_items <pile> <count>`: the pile `loot_<pile>` holds this many items.
api::CommandResult assert_items_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto pile = args.parse<std::string>(0, "pile");
    if (!pile) {
        return std::unexpected(pile.error());
    }
    const auto expected = args.parse<std::uint32_t>(1, "count");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const std::string name = gameplay_api::loot_pile_entity_name(*pile);
    for (const auto& found : live_piles(world)) {
        if (found.name != name) {
            continue;
        }
        if (found.items != *expected) {
            return std::unexpected(args.failure("`" + name + "` holds " + std::to_string(found.items) +
                                                " items, expected " + std::to_string(*expected)));
        }
        return api::CommandOutcome::proceed();
    }
    return std::unexpected(args.failure("there is no pile `" + name + "`"));
}

}  // namespace retreat::modules_world_loot
