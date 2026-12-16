// `trade.*` requests, the trade each tick (offers seen, the swap, the partner's view, items going back), the
// per-player state and this machine's panel and HUD line (port of `session.rs`).
#include <algorithm>
#include <format>
#include <iostream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/ui_grid.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/economy.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/time.hpp"

namespace retreat::modules_direct_trade {

namespace {

namespace api = engine_api;
using api::CommandArgs;
using api::CommandOutcome;
using api::CommandResult;
using api::Entity;
using api::World;
using gameplay_api::CharacterId;
using gameplay_api::ContainerId;
using gameplay_api::ContainerKind;
using gameplay_api::ItemUid;
using gameplay_api::PlacedItem;
using gameplay_api::PlayerCharacter;
using gameplay_api::PlayerId;
using gameplay_api::PlayingCharacter;

ContainerId offer_id(const CharacterId& character) {
    return gameplay_api::container_id(ContainerKind::TradeOffer, character);
}
ContainerId view_id(const CharacterId& character) {
    return gameplay_api::container_id(ContainerKind::TradeView, character);
}
ContainerId bag_id(const CharacterId& character) {
    return gameplay_api::container_id(ContainerKind::Bag, character);
}

void notify(World& world, const CharacterId& character, std::string text) {
    auto& entry = world.resource<TradeNotices>().by_character[character.value];
    if (!text.empty()) {
        ++entry.second;
    }
    entry.first = std::move(text);
}

CommandResult answer(World& world, const CharacterId& character, const std::expected<void, std::string>& result) {
    notify(world, character, result ? std::string{} : result.error());
    return CommandOutcome::proceed();
}

// The character a request acts for, or the answer when there is none.
std::expected<gameplay_api::PlayingBody, CommandResult> requester(World& world, const CommandArgs& args) {
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(CommandResult(std::unexpected(player.error())));
    }
    auto playing = gameplay_api::playing_body(world, *player);
    if (!playing) {
        return std::unexpected(gameplay_api::refused(world, args, "you are not playing a character"));
    }
    return *playing;
}

// Whether bodies `a` and `b` stand within DirectTradeConfig::reach of each other (horizontally).
bool near_each_other(World& world, Entity a, Entity b) {
    const auto* first = world.try_get<const api::Transform>(a);
    const auto* second = world.try_get<const api::Transform>(b);
    if (first == nullptr || second == nullptr) {
        return false;
    }
    const float x = first->translation.x - second->translation.x;
    const float z = first->translation.z - second->translation.z;
    const float reach = world.resource<DirectTradeConfig>().reach;
    return x * x + z * z <= reach * reach;
}

// (base, quantity, x, y) of every item in `container`.
std::vector<OfferLine> offer_lines(World& world, const ContainerId& container) {
    std::vector<OfferLine> lines;
    for (const PlacedItem& placed : gameplay_api::container_items(world, container)) {
        lines.emplace_back(placed.item.base, placed.item.quantity, placed.place.x, placed.place.y);
    }
    return lines;
}

// The signature of the partner's offer as this machine's player sees it (its trade view).
std::uint64_t own_view_signature(World& world) {
    const auto player = gameplay_api::local_player_id(world.resource<api::NetLocalClient>(),
                                                      world.resource<gameplay_api::SoloPlayer>());
    std::optional<gameplay_api::PlayingBody> playing;
    if (player) {
        playing = gameplay_api::playing_body(world, *player);
    }
    if (!playing) {
        return offer_signature({});
    }
    return offer_signature(offer_lines(world, view_id(playing->character.id)));
}

// What an offer holds now.
OfferSeen offer_seen(World& world, const CharacterId& character) {
    OfferSeen seen;
    for (const PlacedItem& placed : gameplay_api::container_items(world, offer_id(character))) {
        seen.emplace_back(placed.item.uid.value, placed.item.quantity);
    }
    return seen;
}

std::string name_of(const std::vector<PlayerCharacter>& playing, const CharacterId& id) {
    for (const PlayerCharacter& found : playing) {
        if (found.character.id == id) {
            return found.character.name;
        }
    }
    return id.value;
}

bool is_playing(const std::vector<PlayerCharacter>& playing, std::string_view id) {
    return std::ranges::any_of(playing, [&](const PlayerCharacter& found) { return found.character.id.value == id; });
}

// The first free place of `item` in a grid holding `placed`, as a placed item of `container`.
std::optional<PlacedItem> place_in(const gameplay_api::ContainerLayout& layout, const std::vector<PlacedItem>& placed,
                                   const gameplay_api::GridItem& item, const ContainerId& container) {
    const auto spot = gameplay_api::first_free_spot(layout.columns, layout.rows, placed, item.size);
    if (!spot) {
        return std::nullopt;
    }
    return PlacedItem{.item = item,
                      .place = gameplay_api::ItemPlace{
                          .container = container, .x = spot->at.x, .y = spot->at.y, .rotated = spot->rotated}};
}

// Moves every item of `a`'s offer into `b`'s bag and back, in one transaction.
std::expected<void, std::string> swap_offers(World& world, const std::vector<PlayerCharacter>& playing,
                                             const CharacterId& a, const CharacterId& b) {
    gameplay_api::ItemTransaction transaction;
    for (const auto& [from, to] : {std::pair{&a, &b}, std::pair{&b, &a}}) {
        const ContainerId bag_name = bag_id(*to);
        const auto bag = gameplay_api::container_of(world, bag_name);
        if (!bag) {
            return std::unexpected(std::format("{}'s bag is not open", name_of(playing, *to)));
        }
        if (bag->layout.kind != gameplay_api::ContainerLayout::Kind::Grid) {
            return std::unexpected("a bag is not a grid");
        }
        std::vector<PlacedItem> placed = gameplay_api::container_items(world, bag_name);
        for (const PlacedItem& offered : gameplay_api::container_items(world, offer_id(*from))) {
            auto moved = place_in(bag->layout, placed, offered.item, bag_name);
            if (!moved) {
                return std::unexpected(
                    std::format("{}'s bag has no room for {}'s offer", name_of(playing, *to), name_of(playing, *from)));
            }
            placed.push_back(*moved);
            transaction.put.push_back(std::move(*moved));
        }
    }
    PlayerId player{.value = 0};
    for (const PlayerCharacter& found : playing) {
        if (found.character.id == a) {
            player = found.player;
            break;
        }
    }
    const auto applied = gameplay_api::apply_item_transaction(world, player, std::move(transaction));
    if (!applied) {
        return std::unexpected(applied.error().message);
    }
    return {};
}

// Offers outside a trade go back into the bag (each item as soon as it fits).
void return_leftovers(World& world, const std::vector<PlayerCharacter>& playing) {
    for (const PlayerCharacter& found : playing) {
        const PlayingCharacter& character = found.character;
        if (world.resource<TradeBook>().trade_of(character.id) != nullptr) {
            continue;
        }
        const ContainerId bag_name = bag_id(character.id);
        const auto bag = gameplay_api::container_of(world, bag_name);
        if (!bag || bag->layout.kind != gameplay_api::ContainerLayout::Kind::Grid) {
            continue;
        }
        const std::vector<PlacedItem> offered = gameplay_api::container_items(world, offer_id(character.id));
        if (offered.empty()) {
            continue;
        }
        std::vector<PlacedItem> placed = gameplay_api::container_items(world, bag_name);
        gameplay_api::ItemTransaction transaction;
        // What does not fit back into the bag goes to the account's town chest.
        std::vector<gameplay_api::GridItem> to_chest;
        for (const PlacedItem& item : offered) {
            auto moved = place_in(bag->layout, placed, item.item, bag_name);
            if (!moved) {
                to_chest.push_back(item.item);
                continue;
            }
            placed.push_back(*moved);
            transaction.put.push_back(std::move(*moved));
        }
        for (gameplay_api::GridItem& item : to_chest) {
            const std::uint64_t uid = item.uid.value;
            const auto delivered =
                gameplay_api::deliver_to_town_chest(world, found.player, character.account, std::move(item), {});
            if (!delivered) {
                std::cerr << "warning: offered item " << uid
                          << " cannot go to the town chest yet: " << delivered.error().message << '\n';
            }
        }
        if (transaction.put.empty()) {
            continue;
        }
        const auto applied = gameplay_api::apply_item_transaction(world, found.player, std::move(transaction));
        if (!applied) {
            std::cerr << "warning: the offer of " << character.id.value
                      << " cannot go back yet: " << applied.error().message << '\n';
        }
    }
}

void set_footer(World& world, Entity entity, std::string text) {
    const auto* footer = world.try_get<const gameplay_api::ContainerFooter>(entity);
    if (footer == nullptr || footer->text != text) {
        world.add<gameplay_api::ContainerFooter>(entity, gameplay_api::ContainerFooter{.text = std::move(text)});
    }
}

// Makes view `view` show copies of `partner`'s offer, at the same places.
void mirror_offer(World& world, const ContainerId& view, const CharacterId& partner, PlayerId player) {
    const std::vector<PlacedItem> offered = gameplay_api::container_items(world, offer_id(partner));
    // Collected first: the changes below would end the walk.
    std::vector<std::pair<Entity, ItemUid>> copies;
    world.for_each_named_in_name_order<const OfferCopy, const gameplay_api::ItemPlace>(
        [&](Entity entity, const OfferCopy& copy, const gameplay_api::ItemPlace& place) {
            if (place.container == view && !world.has<api::RetiredEntity>(entity) &&
                !world.has<api::RemoveNetEntity>(entity)) {
                copies.emplace_back(entity, copy.real);
            }
        });
    for (const auto& [entity, real] : copies) {
        const bool still =
            std::ranges::any_of(offered, [real](const PlacedItem& placed) { return placed.item.uid == real; });
        if (!still) {
            world.add<api::RemoveNetEntity>(entity);
        }
    }
    for (const PlacedItem& placed : offered) {
        gameplay_api::ItemPlace place = placed.place;
        place.container = view;
        gameplay_api::GridItem item = placed.item;
        const auto found = std::ranges::find(copies, placed.item.uid, &std::pair<Entity, ItemUid>::second);
        if (found != copies.end()) {
            const auto* old_item = world.try_get<const gameplay_api::GridItem>(found->first);
            if (old_item != nullptr) {
                item.uid = old_item->uid;
            }
            if (old_item == nullptr || !(*old_item == item)) {
                world.add<gameplay_api::GridItem>(found->first, item);
            }
            const auto* old_place = world.try_get<const gameplay_api::ItemPlace>(found->first);
            if (old_place == nullptr || !(*old_place == place)) {
                world.add<gameplay_api::ItemPlace>(found->first, place);
            }
            continue;
        }
        item.uid = gameplay_api::allocate_display_uid(world);
        const Entity copy =
            gameplay_api::spawn_item(world, PlacedItem{.item = std::move(item), .place = std::move(place)}, player);
        world.add<OfferCopy>(copy, OfferCopy{.real = placed.item.uid});
    }
}

// The partner's offer as each trading character sees it, and the offer windows' footers.
void keep_views(World& world, const std::vector<PlayerCharacter>& playing) {
    const TradeBook book = world.resource<TradeBook>();
    for (const PlayerCharacter& found : playing) {
        const PlayingCharacter& character = found.character;
        const ContainerId view = view_id(character.id);
        const Trade* trade = book.trade_of(character.id);
        if (trade == nullptr) {
            gameplay_api::remove_container(world, view);
            if (const auto offer = gameplay_api::container_entity(world, offer_id(character.id))) {
                set_footer(world, *offer, "Not trading: drag back into the bag");
            }
            continue;
        }
        const CharacterId partner = *trade->partner_of(character.id);
        const std::string partner_name = name_of(playing, partner);
        if (const auto offer = gameplay_api::container_entity(world, offer_id(character.id))) {
            set_footer(world, *offer, trade->confirmed(character.id) ? "You confirmed" : "Drag here, then confirm");
        }
        const auto partner_offer = gameplay_api::container_of(world, offer_id(partner));
        const gameplay_api::ContainerLayout layout =
            partner_offer ? partner_offer->layout : gameplay_api::ContainerLayout::grid(6, 4, 0);
        std::optional<Entity> entity = gameplay_api::container_entity(world, view);
        if (!entity) {
            entity = gameplay_api::spawn_container(world,
                                                   gameplay_api::ItemContainer{.id = view,
                                                                               .kind = ContainerKind::TradeView,
                                                                               .title = partner_name + "'s offer",
                                                                               .layout = layout,
                                                                               .character = character.id,
                                                                               .only_in_safe_area = true,
                                                                               .drop_command = "trade.put",
                                                                               // Not saved (display copies): no record.
                                                                               .record_owner = {},
                                                                               .record_part = {}},
                                                   found.player, std::nullopt);
        }
        set_footer(world, *entity, partner_name + (trade->confirmed(partner) ? " confirmed" : " has not confirmed"));
        mirror_offer(world, view, partner, found.player);
    }
}

// Every playing character's TradeState, private to its player.
void keep_states(World& world, const std::vector<PlayerCharacter>& playing) {
    const TradeBook book = world.resource<TradeBook>();
    std::vector<Entity> stale;
    world.for_each_named_in_name_order<const TradeState>([&](Entity entity, const TradeState& state) {
        if (!world.has<api::RetiredEntity>(entity) && !world.has<api::RemoveNetEntity>(entity) &&
            !is_playing(playing, state.character.value)) {
            stale.push_back(entity);
        }
    });
    for (const Entity entity : stale) {
        world.add<api::RemoveNetEntity>(entity);
    }
    std::erase_if(world.resource<TradeNotices>().by_character,
                  [&](const auto& entry) { return !is_playing(playing, entry.first); });
    std::erase_if(world.resource<TradeSwaps>().by_character,
                  [&](const auto& entry) { return !is_playing(playing, entry.first); });
    for (const PlayerCharacter& found : playing) {
        const PlayingCharacter& character = found.character;
        const Trade* trade = book.trade_of(character.id);
        TradeState state;
        state.character = character.id;
        if (const TradeRequest* request = book.request_for(character.id)) {
            state.requested_by = name_of(playing, request->from);
        }
        if (trade != nullptr) {
            const CharacterId partner = *trade->partner_of(character.id);
            state.partner = name_of(playing, partner);
            state.you_confirmed = trade->confirmed(character.id);
            state.they_confirmed = trade->confirmed(partner);
        }
        const auto& notices = world.resource<TradeNotices>().by_character;
        if (const auto notice = notices.find(character.id.value); notice != notices.end()) {
            state.notice = notice->second.first;
            state.notice_serial = notice->second.second;
        }
        const auto& swaps = world.resource<TradeSwaps>().by_character;
        if (const auto done = swaps.find(character.id.value); done != swaps.end()) {
            state.trades_done = done->second;
        }
        const api::NetPrivateTo privacy{.client_id = found.player.value};
        const std::string name = trade_state_name(character.id);
        if (const auto entity = gameplay_api::named_entity(world, name)) {
            const auto* old_state = world.try_get<const TradeState>(*entity);
            if (old_state == nullptr || !(*old_state == state)) {
                world.add<TradeState>(*entity, state);
            }
            const auto* old_privacy = world.try_get<const api::NetPrivateTo>(*entity);
            if (old_privacy == nullptr || old_privacy->client_id != privacy.client_id) {
                world.add<api::NetPrivateTo>(*entity, privacy);
            }
            continue;
        }
        const Entity entity = world.spawn();
        if (const auto named = world.set_name(entity, name); !named) {
            throw api::FatalError("trade state " + name + " cannot be named");
        }
        world.add<TradeState>(entity, state);
        world.add<api::NetPrivateTo>(entity, privacy);
    }
}

// This machine's player's trade state.
std::optional<TradeState> own_state(World& world) {
    const auto player = gameplay_api::local_player_id(world.resource<api::NetLocalClient>(),
                                                      world.resource<gameplay_api::SoloPlayer>());
    if (!player) {
        return std::nullopt;
    }
    const auto playing = gameplay_api::playing_body(world, *player);
    if (!playing) {
        return std::nullopt;
    }
    const auto entity = gameplay_api::named_entity(world, trade_state_name(playing->character.id));
    if (!entity) {
        return std::nullopt;
    }
    const auto* state = world.try_get<const TradeState>(*entity);
    return state != nullptr ? std::optional<TradeState>(*state) : std::nullopt;
}

std::expected<TradeState, api::CommandError> state_or_fail(World& world, const CommandArgs& args) {
    auto state = own_state(world);
    if (!state) {
        return std::unexpected(args.failure("this machine's player has no trade state (not playing, or not yet sent)"));
    }
    return std::move(*state);
}

template <class Error>
void check(const std::expected<void, Error>& done) {
    if (!done) {
        throw api::FatalError(done.error());
    }
}

}  // namespace

std::uint64_t offer_signature(std::span<const OfferLine> lines) {
    std::vector<OfferLine> sorted(lines.begin(), lines.end());
    std::ranges::sort(sorted);  // Equal lines give equal text, so their order does not matter.
    std::uint64_t hash = 0xcbf29ce484222325ULL;
    for (const auto& [base, quantity, x, y] : sorted) {
        for (const char byte : std::format("{}:{}:{}:{};", base, quantity, x, y)) {
            hash ^= static_cast<std::uint8_t>(byte);
            hash *= 0x00000100000001b3ULL;
        }
    }
    return hash;
}

std::string trade_line(const TradeState& state) {
    std::vector<std::string> parts;
    if (!state.partner.empty()) {
        parts.push_back(std::format("Trading with {}: {}, {} {}", state.partner,
                                    state.you_confirmed ? "you confirmed" : "you have not confirmed", state.partner,
                                    state.they_confirmed ? "confirmed" : "has not confirmed"));
    }
    if (!state.requested_by.empty()) {
        parts.push_back(state.requested_by + " wants to trade");
    }
    if (!state.notice.empty()) {
        parts.push_back(state.notice);
    }
    std::string line;
    for (const std::string& part : parts) {
        line += (line.empty() ? "" : "  |  ") + part;
    }
    return line;
}

CommandResult request_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto name = args.parse<std::string>(0, "name");
    if (!name) {
        return std::unexpected(name.error());
    }
    if (!gameplay_api::route_request(world, "trade.request " + *name)) {
        return CommandOutcome::proceed();
    }
    const auto me = requester(world, args);
    if (!me) {
        return me.error();
    }
    const auto ask = [&]() -> std::expected<void, std::string> {
        if (!gameplay_api::in_safe_area(world, me->entity)) {
            return std::unexpected("trade in the city");
        }
        const auto other = gameplay_api::playing_character_named(world, *name);
        if (!other) {
            return std::unexpected(std::format("nobody called {} is playing", *name));
        }
        const auto body = gameplay_api::playing_body(world, other->player);
        if (!body) {
            return std::unexpected(std::format("{} is not here", *name));
        }
        if (!gameplay_api::in_safe_area(world, body->entity)) {
            return std::unexpected(std::format("{} is not in the city", other->character.name));
        }
        if (!near_each_other(world, me->entity, body->entity)) {
            return std::unexpected(std::format("walk up to {} to trade", other->character.name));
        }
        const std::uint32_t ticks = gameplay_api::ticks_from_seconds(
            world.resource<DirectTradeConfig>().request_seconds, world.resource<api::FixedTime>().timestep_ns());
        return world.resource<TradeBook>().request(me->character.id, other->character.id,
                                                   std::max<std::uint32_t>(ticks, 1));
    };
    return answer(world, me->character.id, ask());
}

CommandResult accept_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    if (!gameplay_api::route_request(world, "trade.accept")) {
        return CommandOutcome::proceed();
    }
    const auto me = requester(world, args);
    if (!me) {
        return me.error();
    }
    bool apart = false;
    if (const TradeRequest* request = world.resource<TradeBook>().request_for(me->character.id)) {
        const CharacterId asker = request->from;
        if (const auto other = gameplay_api::body_of_character(world, asker)) {
            apart = !near_each_other(world, me->entity, other->entity);
        }
    }
    if (apart) {
        return answer(world, me->character.id, std::unexpected("walk up to them to trade"));
    }
    return answer(world, me->character.id, world.resource<TradeBook>().accept(me->character.id));
}

CommandResult decline_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    if (!gameplay_api::route_request(world, "trade.decline")) {
        return CommandOutcome::proceed();
    }
    const auto me = requester(world, args);
    if (!me) {
        return me.error();
    }
    return answer(world, me->character.id, world.resource<TradeBook>().decline(me->character.id));
}

// `trade.confirm [signature]`. A client sends the signature of the partner's offer as it shows it, so a confirmation
// counts only for the offer the player saw. Without a signature (a game without a network, a script on the server) it
// confirms the offers as they are.
CommandResult confirm_command(World& world, const CommandArgs& args) {
    if (args.rest(0).size() > 1) {
        return std::unexpected(args.failure("expected at most the offer's signature"));
    }
    std::optional<std::uint64_t> seen;
    if (args.rest(0).size() == 1) {
        const auto parsed = args.parse<std::uint64_t>(0, "offer signature");
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        seen = *parsed;
    }
    switch (gameplay_api::route(world)) {
        case gameplay_api::Route::SendToServer:
            world.resource<api::NetInputQueue>().push(std::format("trade.confirm {}", own_view_signature(world)));
            return CommandOutcome::proceed();
        case gameplay_api::Route::Ignore:
            return CommandOutcome::proceed();
        case gameplay_api::Route::Decide:
            break;
    }
    const auto me = requester(world, args);
    if (!me) {
        return me.error();
    }
    bool changed = false;
    if (const Trade* trade = world.resource<TradeBook>().trade_of(me->character.id); trade != nullptr && seen) {
        const CharacterId partner = *trade->partner_of(me->character.id);
        changed = *seen != offer_signature(offer_lines(world, offer_id(partner)));
    }
    if (changed) {
        return answer(world, me->character.id, std::unexpected("the offer changed; look again before confirming"));
    }
    return answer(world, me->character.id, world.resource<TradeBook>().confirm(me->character.id));
}

CommandResult cancel_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    if (!gameplay_api::route_request(world, "trade.cancel")) {
        return CommandOutcome::proceed();
    }
    const auto me = requester(world, args);
    if (!me) {
        return me.error();
    }
    const auto partner = world.resource<TradeBook>().cancel(me->character.id);
    if (!partner) {
        return answer(world, me->character.id, std::unexpected(partner.error()));
    }
    notify(world, *partner, me->character.name + " cancelled the trade");
    return answer(world, me->character.id, {});
}

// `trade.put <uid> <x> <y> <0|1>`: an item dropped on the "Your offer" window.
CommandResult put_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(4); !count) {
        return std::unexpected(count.error());
    }
    const auto uid = args.parse<std::uint64_t>(0, "item uid");
    if (!uid) {
        return std::unexpected(uid.error());
    }
    const auto x = args.parse<std::uint32_t>(1, "x");
    if (!x) {
        return std::unexpected(x.error());
    }
    const auto y = args.parse<std::uint32_t>(2, "y");
    if (!y) {
        return std::unexpected(y.error());
    }
    const auto rotated = args.parse<std::uint8_t>(3, "rotated (0 or 1)");
    if (!rotated) {
        return std::unexpected(rotated.error());
    }
    if (*rotated > 1) {
        return std::unexpected(args.failure("rotated must be 0 or 1"));
    }
    if (!gameplay_api::route_request(world, std::format("trade.put {} {} {} {}", *uid, *x, *y, *rotated))) {
        return CommandOutcome::proceed();
    }
    const auto me = requester(world, args);
    if (!me) {
        return me.error();
    }
    if (world.resource<TradeBook>().trade_of(me->character.id) == nullptr) {
        return answer(world, me->character.id, std::unexpected("start a trade first"));
    }
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto moved = gameplay_api::move_item(world, *player, ItemUid{.value = *uid}, offer_id(me->character.id), *x,
                                               *y, *rotated == 1);
    if (!moved) {
        return answer(world, me->character.id, std::unexpected(moved.error().message));
    }
    return answer(world, me->character.id, {});
}

// `trade.toggle` (key T): shows or hides this machine's "Trade" panel.
CommandResult toggle_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    world.resource<PanelWanted>().wanted = !world.resource<PanelWanted>().wanted;
    return CommandOutcome::proceed();
}

// Every tick where the game is decided (see the module docs).
void run_trades(World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    const DirectTradeConfig config = world.resource<DirectTradeConfig>();
    gameplay_api::keep_character_containers(world, ContainerKind::TradeOffer, [&](const PlayingCharacter& playing) {
        return gameplay_api::ItemContainer{
            .id = offer_id(playing.id),
            .kind = ContainerKind::TradeOffer,
            .title = "Your offer",
            .layout = gameplay_api::ContainerLayout::grid(config.columns, config.rows, 0),
            .character = playing.id,
            .only_in_safe_area = true,
            .drop_command = "trade.put",
            .record_owner = gameplay_api::character_record_owner(playing.id),
            .record_part = std::string(trade_record_part)};
    });
    const std::vector<PlayerCharacter> playing = gameplay_api::playing_characters(world);
    std::vector<CharacterId> in_city;
    for (const PlayerCharacter& found : playing) {
        const auto body = gameplay_api::playing_body(world, found.player);
        if (body && gameplay_api::in_safe_area(world, body->entity)) {
            in_city.push_back(found.character.id);
        }
    }
    world.resource<TradeBook>().tick();
    for (const CharacterId& character : world.resource<TradeBook>().keep_only(in_city)) {
        if (std::ranges::find(in_city, character) != in_city.end()) {
            notify(world, character, "the trade ended");
        }
    }
    // Traders who walked out of reach of each other end their trade.
    const std::vector<Trade> open = world.resource<TradeBook>().trades;
    for (const Trade& trade : open) {
        const auto a = gameplay_api::body_of_character(world, trade.a);
        const auto b = gameplay_api::body_of_character(world, trade.b);
        if (a && b && !near_each_other(world, a->entity, b->entity)) {
            [[maybe_unused]] const auto ended = world.resource<TradeBook>().cancel(trade.a);
            notify(world, trade.a, "the trade ended: too far apart");
            notify(world, trade.b, "the trade ended: too far apart");
        }
    }
    const std::vector<Trade> trades = world.resource<TradeBook>().trades;
    for (const Trade& trade : trades) {
        OfferSeen a = offer_seen(world, trade.a);
        OfferSeen b = offer_seen(world, trade.b);
        world.resource<TradeBook>().see_offers(trade.a, std::move(a), std::move(b));
        const Trade* now = world.resource<TradeBook>().trade_of(trade.a);
        if (now == nullptr || !now->both_confirmed()) {
            continue;
        }
        if (const auto swapped = swap_offers(world, playing, trade.a, trade.b)) {
            [[maybe_unused]] const auto ended = world.resource<TradeBook>().cancel(trade.a);
            for (const CharacterId* character : {&trade.a, &trade.b}) {
                ++world.resource<TradeSwaps>().by_character[character->value];
                notify(world, *character, {});
            }
        } else {
            world.resource<TradeBook>().unconfirm(trade.a);
            notify(world, trade.a, swapped.error());
            notify(world, trade.b, swapped.error());
        }
    }
    return_leftovers(world, playing);
    keep_views(world, playing);
    keep_states(world, playing);
    gameplay_api::sync_item_privacy(world);
}

// Every frame: the panel (asked for, a request waiting or trading) and the HUD line (a notice shows for
// DirectTradeConfig::notice_seconds).
void show_trade(World& world) {
    const std::uint64_t now = world.resource<api::RealTime>().elapsed_ns();
    const float seconds = world.resource<DirectTradeConfig>().notice_seconds;
    std::optional<TradeState> state = own_state(world);
    if (state) {
        auto& since = world.resource<NoticeSince>().serial_and_ns;
        if (!since || since->first != state->notice_serial) {
            since = std::pair{state->notice_serial, now};
        }
        if (static_cast<double>(now - since->second) / 1e9 >= static_cast<double>(seconds)) {
            state->notice.clear();
        }
    }
    const bool wanted = world.resource<PanelWanted>().wanted;
    const bool visible = state && (wanted || !state->requested_by.empty() || !state->partner.empty());
    auto& panels = world.resource<api::UiPanels>();
    if (panels.is_visible(panel_id) != visible) {
        check(panels.set_visible(panel_id, visible));
    }
    // Only the buttons that do something now: answer a request, or confirm and cancel a trade.
    const bool requested = state && !state->requested_by.empty();
    const bool trading = state && !state->partner.empty();
    for (const auto& [entry, show] : {std::pair<const char*, bool>{"accept", requested},
                                      {"decline", requested},
                                      {"confirm", trading},
                                      {"cancel", trading}}) {
        const std::vector<api::UiButtonEntry> entries = panels.visible_entries(panel_id);
        const bool shown = std::ranges::any_of(
            entries, [&entry](const api::UiButtonEntry& shown_entry) { return shown_entry.id == entry; });
        if (shown != show) {
            check(show ? panels.show_entry(panel_id, entry) : panels.hide_entry(panel_id, entry));
        }
    }
    // The line steps aside while item windows are open (the trade windows' footers say who confirmed).
    const auto* grids = world.try_resource<api::UiGrids>();
    const bool windows_open = grids != nullptr && !grids->empty();
    const std::string line = state && !windows_open ? trade_line(*state) : std::string{};
    auto& hud = world.resource<api::UiHud>();
    const api::HudState* widget = hud.widget(trade_widget);
    if (widget == nullptr) {
        return;
    }
    if (widget->text != line) {
        check(hud.set_text(trade_widget, line));
        check(hud.set_style(trade_widget, api::HudStyle{.color = api::SrgbColor{0.6F, 0.9F, 1.0F, 1.0F},
                                                        .panel = api::SrgbColor{0.0F, 0.0F, 0.0F, 0.55F}}));
    }
    const bool shown = !line.empty();
    if (hud.widget(trade_widget)->visible != shown) {
        check(hud.set_visible(trade_widget, shown));
    }
}

CommandResult assert_partner_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    auto expected = args.parse<std::string>(0, "name");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto state = state_or_fail(world, args);
    if (!state) {
        return std::unexpected(state.error());
    }
    if (*expected == "nobody") {
        expected->clear();
    }
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    if (std::ranges::equal(state->partner, *expected, {}, lower, lower)) {
        return CommandOutcome::proceed();
    }
    return std::unexpected(args.failure(std::format("trading with `{}`, expected `{}`", state->partner, *expected)));
}

CommandResult assert_offered_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::uint32_t>(0, "count");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto state = state_or_fail(world, args);
    if (!state) {
        return std::unexpected(state.error());
    }
    const std::size_t count = gameplay_api::container_items(world, view_id(state->character)).size();
    if (count == *expected) {
        return CommandOutcome::proceed();
    }
    return std::unexpected(
        args.failure(std::format("the partner offers {} items here, expected {}", count, *expected)));
}

CommandResult assert_notice_command(World& world, const CommandArgs& args) {
    std::string expected;
    for (const auto& word : args.rest(0)) {
        expected += (expected.empty() ? "" : " ") + std::string(word);
    }
    const auto state = state_or_fail(world, args);
    if (!state) {
        return std::unexpected(state.error());
    }
    if (state->notice == expected) {
        return CommandOutcome::proceed();
    }
    return std::unexpected(
        args.failure(std::format("the trade notice is `{}`, expected `{}`", state->notice, expected)));
}

}  // namespace retreat::modules_direct_trade
