// The one atomic item operation and the world helpers item modules share (port of `item_world.rs`).
//
// Atomic transfers (ItemTransaction, apply_item_transaction): every change of items (a move between two owners'
// containers, a stack merge, new items, a gold deposit with the new balance) is first computed as data, then all
// touched containers' records (and any extra records, such as a balance) are written in one RecordStore batch, and only
// when that write succeeded is the world changed. A crash therefore leaves either the old or the new state on disk,
// never an item in two places or in none. Containers are saved in the contract's format (container_record) under their
// own record_owner / record_part, whichever module moves the items.
//
// Unique ids (allocate_item_uids): uids come from a counter whose reservation is saved (record `items` / `item_uids`)
// before any uid of the block is handed out, so a restart never hands out a uid twice; a crash only skips the rest of a
// block. Every world server of a game shares the records, so the reservation is written only if no other server
// reserved in between (it reads again and retries), and uids stay unique across worlds.
//
// Records several servers write (one town chest for all of an account's characters in all worlds). Every open container
// remembers the record it was read from or last wrote (ContainerRecordSeen, server only), and every transaction writes
// only if each touched container's record is still that one (RecordBatch::expect_unchanged). When another server
// changed it, nothing is written or changed, the container is made to match its record again
// (refresh_container_from_record) and the player is told to look again. A module whose container another server may
// change also calls refresh_container_from_record now and then (the town chest does).
//
// These helpers take the World because they act for a command; they hold no state between ticks except the uid counter
// (a server-only resource, not simulation state).
//
// Entity names: a retired item keeps `item_<uid>` for a while, so lookups take the one live entity of a name.
#pragma once

#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::gameplay_api {

// The data version of a saved container.
inline constexpr std::uint32_t container_record_version = 1;
// How many uids one saved reservation covers.
inline constexpr std::uint64_t item_uid_block = 1000;
// Where the uid reservation is saved.
inline constexpr std::string_view item_uid_record_owner = "items";
inline constexpr std::string_view item_uid_record_part = "item_uids";

// A short message for the player about their items (a refusal), on the character's body (shared). `serial` grows with
// each message, so the same text twice is shown twice.
struct ItemNotice {
    std::string text;
    std::uint32_t serial = 0;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.item_notice"};
    static void net_fields(auto& self, auto&& field) {
        field("text", self.text);
        field("serial", self.serial);
    }
    [[nodiscard]] bool operator==(const ItemNotice&) const = default;
};

// The record an open container was read from or last wrote (empty: there was no record). Only on the authoritative
// machine, never sent; see "Records several servers write" above.
struct ContainerRecordSeen {
    std::optional<engine_store::StoredRecord> record;
};

// The live entity called `name` (retired and removed ones excluded).
[[nodiscard]] std::optional<engine_api::Entity> named_entity(engine_api::World& world, std::string_view name);

// A live body that plays a saved character.
struct PlayingBody {
    engine_api::Entity entity{};
    PlayingCharacter character;
};
// The live body of `player` that plays a saved character.
[[nodiscard]] std::optional<PlayingBody> playing_body(engine_api::World& world, PlayerId player);

struct CharacterBody {
    engine_api::Entity entity{};
    PlayerId player;
};
// The live body playing `character`, and its player.
[[nodiscard]] std::optional<CharacterBody> body_of_character(engine_api::World& world, const CharacterId& character);

// The level of a body (1 without CharacterLevel).
[[nodiscard]] std::uint32_t character_level(engine_api::World& world, engine_api::Entity body);
// Whether a body stands in a safe area. A map without areas is all safe.
[[nodiscard]] bool in_safe_area(engine_api::World& world, engine_api::Entity body);

// The entity of a container.
[[nodiscard]] std::optional<engine_api::Entity> container_entity(engine_api::World& world, const ContainerId& id);
// A container's description (a copy).
[[nodiscard]] std::optional<ItemContainer> container_of(engine_api::World& world, const ContainerId& id);
// The items in a container, by uid.
[[nodiscard]] std::vector<PlacedItem> container_items(engine_api::World& world, const ContainerId& id);
// An item and where it is.
[[nodiscard]] std::optional<PlacedItem> placed_item(engine_api::World& world, ItemUid uid);

// The record key of a container's items.
[[nodiscard]] engine_store::RecordKey container_key(const ItemContainer& container);
// The saved form of a container's items: `{"items": [...]}`.
[[nodiscard]] engine_store::Json container_record(std::span<const PlacedItem> items);
// The items of a saved container record, placed in `container`.
[[nodiscard]] std::expected<std::vector<PlacedItem>, GameplayError> items_from_record(const engine_store::Json& data,
                                                                                      const ContainerId& container);

struct ContainerRead {
    std::optional<engine_store::StoredRecord> record;
    std::vector<PlacedItem> items;
};
// The saved record of `container` and its items (none when there are no records or no record yet). A record that cannot
// be read is an error naming the container: the caller must not overwrite it.
[[nodiscard]] std::expected<ContainerRead, GameplayError> read_container(engine_api::World& world,
                                                                         const ItemContainer& container);

// Spawns a container entity (private to `player`) that was read from `seen` (ContainerRead::record; empty for a
// container without a record).
engine_api::Entity spawn_container(engine_api::World& world, ItemContainer container, PlayerId player,
                                   std::optional<engine_store::StoredRecord> seen);
// Makes open container `id` match its record again if another server changed the record: items gone from the record
// leave the world, new ones appear (private to the container's player), moved ones move. Returns whether anything
// changed. Authoritative machine only (a machine without records changes nothing).
[[nodiscard]] std::expected<bool, GameplayError> refresh_container_from_record(engine_api::World& world,
                                                                               const ContainerId& id);
// Spawns an item entity (private to `player`).
engine_api::Entity spawn_item(engine_api::World& world, PlacedItem placed, PlayerId player);
// Removes a container and its items from the world (their records stay).
void remove_container(engine_api::World& world, const ContainerId& id);
// Keeps every container, its items and every wallet private to the player whose body plays their character (a takeover
// changes the player). Item modules call it every tick on the server.
void sync_item_privacy(engine_api::World& world);

// Shows `text` to the player of `body` (its ItemNotice).
void show_item_notice(engine_api::World& world, engine_api::Entity body, std::string text);
// Clears the player's item notice after a request that succeeded (an old refusal no longer applies).
void clear_item_notice(engine_api::World& world, engine_api::Entity body);

// Hands out `count` new item uids. Fails only when the reservation cannot be saved.
[[nodiscard]] std::expected<std::vector<ItemUid>, GameplayError> allocate_item_uids(engine_api::World& world,
                                                                                    std::uint64_t count);

// New data of a record, with its data version.
struct ExtraRecordPut {
    engine_store::RecordKey key;
    std::uint32_t version = 0;
    engine_store::Json data;
};
// A record that must still be what this server read (empty: still absent).
struct ExtraRecordExpectation {
    engine_store::RecordKey key;
    std::optional<engine_store::StoredRecord> seen;
};
// Records written in the same batch as the items (a balance).
struct ExtraRecords {
    std::vector<ExtraRecordPut> put;
    // The batch is written only if each of these records is unchanged. For records another server may write too.
    std::vector<ExtraRecordExpectation> expect_unchanged;
    // Records removed in the same batch (a market listing that was bought). Rust: ExtraRecords::delete (renamed:
    // C++ keyword).
    std::vector<engine_store::RecordKey> remove;
};

// A set of item changes that happens all at once.
struct ItemTransaction {
    // New items, or new values of existing ones (by uid), with their place.
    std::vector<PlacedItem> put;
    // Items that stop existing (merged into a stack, deposited).
    std::vector<ItemUid> remove;
    // More records written in the same batch (e.g. a balance).
    ExtraRecords records;
};

// Applies `transaction` for `player`: saves every touched container (and the extra records) in one atomic batch, then
// changes the world. Nothing changes when the save fails. New items are private to `player`. When another server
// changed a touched container's record since this one read it, nothing is saved or changed, that container is made to
// match its record again and the error tells the player to look again.
[[nodiscard]] std::expected<void, GameplayError> apply_item_transaction(engine_api::World& world, PlayerId player,
                                                                        ItemTransaction transaction);

// Moves every item of the open containers `sources` into a new record `target` (contract container format, items one
// per row from the top-left) in one batch: each source's record becomes empty and `target` is written only if it did
// not exist; then the items leave the world. Returns the items, in container order then uid. A source that is not open
// has nothing to give. Used by a death: carried and equipped items go into the corpse's record, so a crash leaves them
// either on the character or in the corpse, never both or neither. Authoritative machine; without records only the
// world changes.
[[nodiscard]] std::expected<std::vector<GridItem>, GameplayError> pack_into_record(
    engine_api::World& world, std::span<const ContainerId> sources, const engine_store::RecordKey& target);

// Moves item `uid` to `(x, y, rotated)` of container `to`, for `player`: the one contract operation for moving items
// between containers, whatever module owns them. Checks ownership, both containers' rules (plan_move) and saves
// atomically. The error is for the player. A shop copy dragged out writes ShopTakeRequested instead.
[[nodiscard]] std::expected<void, GameplayError> move_item(engine_api::World& world, PlayerId player, ItemUid uid,
                                                           const ContainerId& to, std::uint32_t x, std::uint32_t y,
                                                           bool rotated);

// What a character has equipped (its open equipment container; empty when it has none here).
[[nodiscard]] std::vector<GridItem> equipped_items(engine_api::World& world, const CharacterId& character);
// What `body` holds in `slot`, if anything (and if this machine sees its equipment).
[[nodiscard]] std::optional<GridItem> equipped_in(engine_api::World& world, engine_api::Entity body, EquipSlot slot);

struct WieldedWeapon {
    GridItem item;
    WeaponProfile profile;
};
// The weapon in `body`'s main hand and what it does (empty: bare hands, or no equipment here).
[[nodiscard]] std::optional<WieldedWeapon> wielded_weapon(engine_api::World& world, engine_api::Entity body);
// Whether `body` holds a shield in its off hand.
[[nodiscard]] bool holds_shield(engine_api::World& world, engine_api::Entity body);
// Whether this machine decides the game (a server, or a game without a network).
[[nodiscard]] bool is_authority(engine_api::World& world);

// A live body that plays a saved character: its player and character.
struct PlayerCharacter {
    PlayerId player;
    PlayingCharacter character;
};
// Every live body that plays a saved character, by character id.
[[nodiscard]] std::vector<PlayerCharacter> playing_characters(engine_api::World& world);
// Whether `character` has a service window other than one of `own` kind open: a chest, a loot pile, a shop or a trade.
// A shop's panel steps aside then, so the windows fit below the top-right panels in a short view.
[[nodiscard]] bool other_service_window_open(engine_api::World& world, const CharacterId& character, ContainerKind own);
// The playing character named `name` (compared ignoring ASCII case) and its player.
[[nodiscard]] std::optional<PlayerCharacter> playing_character_named(engine_api::World& world, std::string_view name);

// Opens a container: spawns it and its saved items for `player`. A record that cannot be read leaves it closed, so it
// is never overwritten with nothing.
[[nodiscard]] std::expected<void, GameplayError> open_container(engine_api::World& world, ItemContainer container,
                                                                PlayerId player);
// On the authoritative machine, every tick: every playing character has its container of `kind` (made by `make`, filled
// from its record), and containers of `kind` whose character stopped playing are removed (their records stay). Item
// modules call it for their own kind.
void keep_character_containers(engine_api::World& world, ContainerKind kind,
                               const std::function<ItemContainer(const PlayingCharacter&)>& make);
// Removes containers of `kind` whose character no longer plays (authoritative machine only).
void close_orphan_containers(engine_api::World& world, ContainerKind kind);

// The whole of a `<module>.put <uid> <x> <y> <0|1>` request (a drop on a container of `kind` of the sender's
// character): routed like every player request, then move_item; a refusal is the player's notice. `command` is the
// command id, to send the line on.
[[nodiscard]] engine_api::CommandResult put_request(engine_api::World& world, const engine_api::CommandArgs& args,
                                                    std::string_view command, ContainerKind kind);

// An amount of a stackable base.
struct StackAmount {
    std::string base;
    std::uint32_t quantity = 0;
};
// What add_to_container puts in.
struct NewItems {
    // Items that do not stack, each to the first free spot (their uid is replaced by a new one).
    std::vector<GridItem> unique;
    // Onto its stacks, then new stacks.
    std::optional<StackAmount> stack;
};

// Puts `items` into grid container `to` for `player`, with new uids, plus `records` in the same atomic batch (a
// balance). Fails, changing nothing, when not everything fits. Returns the uids of the new items.
[[nodiscard]] std::expected<std::vector<ItemUid>, GameplayError> add_to_container(engine_api::World& world,
                                                                                  PlayerId player,
                                                                                  const ContainerId& to, NewItems items,
                                                                                  ExtraRecords records);

}  // namespace retreat::gameplay_api
