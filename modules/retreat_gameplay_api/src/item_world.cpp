#include "retreat_gameplay_api/item_world.hpp"

#include <algorithm>
#include <cstddef>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <utility>

#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/economy.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/wallet.hpp"

namespace retreat::gameplay_api {

namespace {

using engine_api::Entity;
using engine_api::World;
using engine_store::Json;

// How often a uid reservation is tried again when another server reserved at the same moment.
constexpr std::size_t uid_reservation_attempts = 8;

// Server-only, not simulation state.
struct ItemUidCounter {
    std::uint64_t next = 0;
    std::uint64_t reserved_until = 0;
};

std::unexpected<GameplayError> refusal(std::string message) {
    return std::unexpected(invalid_data(std::move(message)));
}

// The contract has no logger; stderr, as in acting.cpp.
void log_error(const std::string& message) {
    std::cerr << "error: " << message << '\n';
}

bool is_live(World& world, Entity entity) {
    return !world.has<engine_api::RetiredEntity>(entity) && !world.has<engine_api::RemoveNetEntity>(entity);
}

bool has_live_body(World& world, Entity entity) {
    return !world.has<engine_api::RetiredEntity>(entity) && !world.has<engine_api::RemovePhysicsBody>(entity);
}

// Not spawn_named: a retired entity may still hold the name.
Entity spawn_with_name(World& world, const std::string& name) {
    const Entity entity = world.spawn();
    if (!world.set_name(entity, name)) {
        throw engine_api::FatalError("an item entity needs a name");
    }
    return entity;
}

template <class T>
void set_if_changed(World& world, Entity entity, const T& value) {
    const T* current = world.try_get<const T>(entity);
    if (current == nullptr || !(*current == value)) {
        world.add<T>(entity, value);
    }
}

void remove_item_entity(World& world, ItemUid uid) {
    if (const auto entity = named_entity(world, item_entity_name(uid))) {
        world.add<engine_api::RemoveNetEntity>(*entity);
    }
}

// ---- reading a saved record ----

std::optional<std::uint64_t> unsigned_of(const Json& value, std::uint64_t max) {
    if (value.is_number_unsigned()) {
        const auto number = value.get<std::uint64_t>();
        return number <= max ? std::optional(number) : std::nullopt;
    }
    if (value.is_number_integer()) {
        const auto number = value.get<std::int64_t>();
        if (std::cmp_greater_equal(number, 0) && std::cmp_less_equal(number, max)) {
            return static_cast<std::uint64_t>(number);
        }
    }
    return std::nullopt;
}

std::optional<std::int32_t> i32_of(const Json& value) {
    if (value.is_number_unsigned()) {
        const auto number = value.get<std::uint64_t>();
        if (std::cmp_less_equal(number, std::numeric_limits<std::int32_t>::max())) {
            return static_cast<std::int32_t>(number);
        }
        return std::nullopt;
    }
    if (value.is_number_integer()) {
        const auto number = value.get<std::int64_t>();
        if (std::in_range<std::int32_t>(number)) {
            return static_cast<std::int32_t>(number);
        }
    }
    return std::nullopt;
}

// Reads the fields of one saved item; remembers the first one that is missing or wrong.
class SavedFields {
public:
    explicit SavedFields(const Json& object) : object_(&object) {}

    std::uint64_t number(const char* key, std::uint64_t max) {
        const Json* value = find(key);
        const auto read = value == nullptr ? std::nullopt : unsigned_of(*value, max);
        if (!read) {
            fail(key);
        }
        return read.value_or(0);
    }
    std::uint32_t u32(const char* key) {
        return static_cast<std::uint32_t>(number(key, std::numeric_limits<std::uint32_t>::max()));
    }
    std::string text(const char* key) {
        const Json* value = find(key);
        if (value == nullptr || !value->is_string()) {
            fail(key);
            return {};
        }
        return value->get<std::string>();
    }
    bool flag(const char* key) {
        const Json* value = find(key);
        if (value == nullptr || !value->is_boolean()) {
            fail(key);
            return false;
        }
        return value->get<bool>();
    }
    const Json* find(const char* key) const {
        if (!object_->is_object()) {
            return nullptr;
        }
        const auto found = object_->find(key);
        return found == object_->end() ? nullptr : &*found;
    }
    void fail(const char* key) {
        if (problem_.empty()) {
            problem_ = std::string("an item has a missing or wrong `") + key + "`";
        }
    }
    [[nodiscard]] const std::string& problem() const {
        return problem_;
    }

private:
    // Points into the caller's record.
    const Json* object_;
    std::string problem_;
};

std::expected<PlacedItem, std::string> saved_item(const Json& entry, const ContainerId& container) {
    constexpr std::uint64_t max_u32 = std::numeric_limits<std::uint32_t>::max();
    SavedFields fields(entry);
    PlacedItem placed;
    placed.item.uid = ItemUid{.value = fields.number("uid", std::numeric_limits<std::uint64_t>::max())};
    placed.item.base = fields.text("base");
    placed.item.rarity = fields.text("rarity");
    const Json* affixes = fields.find("affixes");
    if (affixes == nullptr || !affixes->is_array()) {
        fields.fail("affixes");
    } else {
        for (const Json& pair : *affixes) {
            const bool shaped = pair.is_array() && pair.size() == 2 && pair[0].is_string();
            const std::optional<std::int32_t> value = shaped ? i32_of(pair[1]) : std::nullopt;
            if (!value) {
                fields.fail("affixes");
                break;
            }
            placed.item.affixes.push_back(RolledAffix{.affix = pair[0].get<std::string>(), .value = *value});
        }
    }
    placed.item.level_requirement = fields.u32("level");
    placed.item.quantity = fields.u32("quantity");
    const Json* size = fields.find("size");
    const bool two = size != nullptr && size->is_array() && size->size() == 2;
    const auto width = two ? unsigned_of((*size)[0], max_u32) : std::nullopt;
    const auto height = two ? unsigned_of((*size)[1], max_u32) : std::nullopt;
    if (!width || !height) {
        fields.fail("size");
    } else {
        placed.item.size = UVec2{static_cast<std::uint32_t>(*width), static_cast<std::uint32_t>(*height)};
    }
    placed.place.container = container;
    placed.place.x = fields.u32("x");
    placed.place.y = fields.u32("y");
    placed.place.rotated = fields.flag("rotated");
    if (!fields.problem().empty()) {
        return std::unexpected(fields.problem());
    }
    return placed;
}

// ---- uids ----

struct Reservation {
    std::uint64_t start = 0;
    std::uint64_t until = 0;
};

// Saves a new reservation of at least `count` uids from `next` on, after whatever any server reserved. Written only if
// nobody reserved since it was read (the record is shared by every world server), else read again.
std::expected<Reservation, GameplayError> reserve_item_uids(engine_store::RecordStore& store, std::uint64_t next,
                                                            std::uint64_t count) {
    const engine_store::RecordKey key{.owner = std::string(item_uid_record_owner),
                                      .part = std::string(item_uid_record_part)};
    for (std::size_t attempt = 0; attempt < uid_reservation_attempts; ++attempt) {
        const auto record = store.read(key);
        if (!record) {
            return refusal("the item id counter cannot be read: " + record.error().message);
        }
        std::uint64_t saved = 1;
        if (*record && (*record)->data.is_object() && (*record)->data.contains("reserved_until")) {
            saved = unsigned_of((*record)->data.at("reserved_until"), std::numeric_limits<std::uint64_t>::max())
                        .value_or(1);
        }
        const std::uint64_t start = std::max(next, saved);
        const std::uint64_t until = start + std::max(count, item_uid_block);
        Json data = Json::object();
        data["reserved_until"] = until;
        engine_store::RecordBatch batch;
        batch.expect_unchanged(key, *record).put(key, 1, std::move(data));
        const auto written = store.write(batch);
        if (written) {
            return Reservation{.start = start, .until = until};
        }
        if (written.error().code != engine_store::RecordErrorCode::Conflict) {
            return refusal("the item id counter cannot be saved: " + written.error().message);
        }
    }
    return refusal("the item id counter changed " + std::to_string(uid_reservation_attempts) +
                   " times while reserving; try again");
}

// After a refused write: makes the open container saved at `key` match its record again and returns the player's
// message.
std::string changed_elsewhere(World& world, const engine_store::RecordKey& key) {
    std::optional<ItemContainer> changed;
    world.for_each_named_in_name_order<const ItemContainer>([&](Entity entity, const ItemContainer& container) {
        if (!changed && is_live(world, entity) && container_key(container) == key) {
            changed = container;
        }
    });
    if (!changed) {
        return "that changed on another of your characters at the same moment; nothing moved, try again";
    }
    if (const auto refreshed = refresh_container_from_record(world, changed->id); !refreshed) {
        log_error(changed->id.value + " cannot be read again: " + refreshed.error().message);
    }
    return "the " + lowercase_ascii(changed->title) +
           " was changed by another of your characters; nothing moved, look again and retry";
}

}  // namespace

std::optional<Entity> named_entity(World& world, std::string_view name) {
    const auto found = world.find_by_name(name);
    if (found) {
        return is_live(world, *found) ? std::optional(*found) : std::nullopt;
    }
    if (found.error().code != engine_api::NameErrorCode::Ambiguous) {
        return std::nullopt;
    }
    std::optional<Entity> live;
    world.for_each_named_in_name_order<>([&](Entity entity) {
        if (!live && world.name_of(entity) == name && is_live(world, entity)) {
            live = entity;
        }
    });
    return live;
}

std::optional<PlayingBody> playing_body(World& world, PlayerId player) {
    std::optional<PlayingBody> body;
    world.for_each_named_in_name_order<const PlayerId, const PlayingCharacter>(
        [&](Entity entity, const PlayerId& found, const PlayingCharacter& character) {
            if (!body && found == player && has_live_body(world, entity)) {
                body = PlayingBody{.entity = entity, .character = character};
            }
        });
    return body;
}

std::optional<CharacterBody> body_of_character(World& world, const CharacterId& character) {
    std::optional<CharacterBody> body;
    world.for_each_named_in_name_order<const PlayerId, const PlayingCharacter>(
        [&](Entity entity, const PlayerId& player, const PlayingCharacter& playing) {
            if (!body && playing.id == character && has_live_body(world, entity)) {
                body = CharacterBody{.entity = entity, .player = player};
            }
        });
    return body;
}

std::uint32_t character_level(World& world, Entity body) {
    const auto* level = world.try_get<const CharacterLevel>(body);
    return level == nullptr ? 1 : level->value;
}

bool in_safe_area(World& world, Entity body) {
    const auto& areas = world.resource<const MapAreas>();
    if (areas.areas.empty()) {
        return true;
    }
    const auto* in_area = world.try_get<const InArea>(body);
    const Area* area = in_area == nullptr ? nullptr : areas.get(in_area->area.value);
    return area != nullptr && area->rules.safe;
}

std::optional<Entity> container_entity(World& world, const ContainerId& id) {
    return named_entity(world, container_entity_name(id));
}

std::optional<ItemContainer> container_of(World& world, const ContainerId& id) {
    const auto entity = container_entity(world, id);
    if (!entity) {
        return std::nullopt;
    }
    const auto* container = world.try_get<const ItemContainer>(*entity);
    return container == nullptr ? std::nullopt : std::optional(*container);
}

std::vector<PlacedItem> container_items(World& world, const ContainerId& id) {
    std::vector<PlacedItem> items;
    world.for_each_named_in_name_order<const GridItem, const ItemPlace>(
        [&](Entity entity, const GridItem& item, const ItemPlace& place) {
            if (place.container == id && is_live(world, entity)) {
                items.push_back(PlacedItem{.item = item, .place = place});
            }
        });
    std::ranges::stable_sort(items, {}, [](const PlacedItem& placed) { return placed.item.uid; });
    return items;
}

std::optional<PlacedItem> placed_item(World& world, ItemUid uid) {
    const auto entity = named_entity(world, item_entity_name(uid));
    if (!entity) {
        return std::nullopt;
    }
    const auto* item = world.try_get<const GridItem>(*entity);
    const auto* place = world.try_get<const ItemPlace>(*entity);
    if (item == nullptr || place == nullptr) {
        return std::nullopt;
    }
    return PlacedItem{.item = *item, .place = *place};
}

engine_store::RecordKey container_key(const ItemContainer& container) {
    return engine_store::RecordKey{.owner = container.record_owner, .part = container.record_part};
}

Json container_record(std::span<const PlacedItem> items) {
    Json saved = Json::array();
    for (const PlacedItem& placed : items) {
        Json affixes = Json::array();
        for (const RolledAffix& affix : placed.item.affixes) {
            Json pair = Json::array();
            pair.push_back(affix.affix);
            pair.push_back(affix.value);
            affixes.push_back(std::move(pair));
        }
        Json size = Json::array();
        size.push_back(placed.item.size.x);
        size.push_back(placed.item.size.y);
        Json entry = Json::object();
        entry["uid"] = placed.item.uid.value;
        entry["base"] = placed.item.base;
        entry["rarity"] = placed.item.rarity;
        entry["affixes"] = std::move(affixes);
        entry["level"] = placed.item.level_requirement;
        entry["quantity"] = placed.item.quantity;
        entry["size"] = std::move(size);
        entry["x"] = placed.place.x;
        entry["y"] = placed.place.y;
        entry["rotated"] = placed.place.rotated;
        saved.push_back(std::move(entry));
    }
    Json record = Json::object();
    record["items"] = std::move(saved);
    return record;
}

std::expected<std::vector<PlacedItem>, GameplayError> items_from_record(const Json& data,
                                                                        const ContainerId& container) {
    if (!data.is_object() || !data.contains("items")) {
        return refusal("the record has no `items`");
    }
    const Json& saved = data.at("items");
    if (!saved.is_array()) {
        return refusal("the items cannot be read: `items` is not a list");
    }
    std::vector<PlacedItem> items;
    for (const Json& entry : saved) {
        auto placed = saved_item(entry, container);
        if (!placed) {
            return refusal("the items cannot be read: " + placed.error());
        }
        items.push_back(std::move(*placed));
    }
    return items;
}

std::expected<ContainerRead, GameplayError> read_container(World& world, const ItemContainer& container) {
    const engine_store::RecordStore* store = world.try_resource<engine_store::RecordStore>();
    if (store == nullptr) {
        return ContainerRead{};
    }
    const engine_store::RecordKey key = container_key(container);
    const std::string prefix = container.id.value + ": ";
    auto record = store->read(key);
    if (!record) {
        return refusal(prefix + record.error().message);
    }
    if (!*record) {
        return ContainerRead{};
    }
    if (const auto version = (*record)->check_not_newer_than(key, container_record_version); !version) {
        return refusal(prefix + version.error().message);
    }
    auto items = items_from_record((*record)->data, container.id);
    if (!items) {
        return refusal(prefix + items.error().message);
    }
    return ContainerRead{.record = std::move(*record), .items = std::move(*items)};
}

Entity spawn_container(World& world, ItemContainer container, PlayerId player,
                       std::optional<engine_store::StoredRecord> seen) {
    const Entity entity = spawn_with_name(world, container_entity_name(container.id));
    world.add<ItemContainer>(entity, std::move(container));
    world.add<ContainerRecordSeen>(entity, ContainerRecordSeen{.record = std::move(seen)});
    world.add<engine_api::NetPrivateTo>(entity, engine_api::NetPrivateTo{.client_id = player.value});
    return entity;
}

std::expected<bool, GameplayError> refresh_container_from_record(World& world, const ContainerId& id) {
    const auto entity = container_entity(world, id);
    if (!entity) {
        return false;
    }
    const std::optional<ItemContainer> container = container_of(world, id);
    if (!container || world.try_resource<engine_store::RecordStore>() == nullptr) {
        return false;
    }
    auto read = read_container(world, *container);
    if (!read) {
        return std::unexpected(std::move(read.error()));
    }
    const auto* seen = world.try_get<const ContainerRecordSeen>(*entity);
    if (seen != nullptr && seen->record == read->record) {
        return false;
    }
    const auto* private_to = world.try_get<const engine_api::NetPrivateTo>(*entity);
    const PlayerId player{.value = private_to == nullptr ? 0 : private_to->client_id};
    for (const PlacedItem& placed : container_items(world, id)) {
        const bool kept = std::ranges::any_of(
            read->items, [&](const PlacedItem& other) { return other.item.uid == placed.item.uid; });
        if (!kept) {
            remove_item_entity(world, placed.item.uid);
        }
    }
    for (PlacedItem& placed : read->items) {
        const auto item = named_entity(world, item_entity_name(placed.item.uid));
        if (!item) {
            spawn_item(world, std::move(placed), player);
            continue;
        }
        const auto* here = world.try_get<const ItemPlace>(*item);
        if (here == nullptr || here->container != id) {
            // Uids are unique across servers, so this means damaged records: never show one item twice.
            log_error("item " + std::to_string(placed.item.uid.value) + " of the record of " + id.value +
                      " is also in another container here; left out");
            continue;
        }
        set_if_changed(world, *item, placed.item);
        set_if_changed(world, *item, placed.place);
    }
    world.add<ContainerRecordSeen>(*entity, ContainerRecordSeen{.record = std::move(read->record)});
    return true;
}

Entity spawn_item(World& world, PlacedItem placed, PlayerId player) {
    const Entity entity = spawn_with_name(world, item_entity_name(placed.item.uid));
    world.add<GridItem>(entity, std::move(placed.item));
    world.add<ItemPlace>(entity, std::move(placed.place));
    world.add<engine_api::NetPrivateTo>(entity, engine_api::NetPrivateTo{.client_id = player.value});
    return entity;
}

void remove_container(World& world, const ContainerId& id) {
    for (const PlacedItem& placed : container_items(world, id)) {
        remove_item_entity(world, placed.item.uid);
    }
    if (const auto entity = container_entity(world, id)) {
        world.add<engine_api::RemoveNetEntity>(*entity);
    }
}

void sync_item_privacy(World& world) {
    std::map<CharacterId, std::uint32_t> owners;
    for (const PlayerCharacter& playing : playing_characters(world)) {
        owners[playing.character.id] = playing.player.value;
    }
    std::map<ContainerId, CharacterId> containers;
    std::vector<std::pair<Entity, std::uint32_t>> changes;
    const auto own = [&](Entity entity, const CharacterId& character) {
        const auto owner = owners.find(character);
        if (owner == owners.end()) {
            return;
        }
        const auto* current = world.try_get<const engine_api::NetPrivateTo>(entity);
        if (current == nullptr || current->client_id != owner->second) {
            changes.emplace_back(entity, owner->second);
        }
    };
    // Only containers, items and wallets (not every entity of the world, several times a tick). The changes do not
    // depend on the order, so storage order is fine.
    for (const Entity entity : world.holders_of<ItemContainer>()) {
        if (is_live(world, entity)) {
            const auto& container = world.get<const ItemContainer>(entity);
            containers[container.id] = container.character;
            own(entity, container.character);
        }
    }
    for (const Entity entity : world.holders_of<ItemPlace>()) {
        if (!is_live(world, entity) || world.has<ItemContainer>(entity)) {
            continue;
        }
        const auto container = containers.find(world.get<const ItemPlace>(entity).container);
        if (container != containers.end()) {
            own(entity, container->second);
        }
    }
    for (const Entity entity : world.holders_of<Wallet>()) {
        if (is_live(world, entity) && !world.has<ItemContainer>(entity) && !world.has<ItemPlace>(entity)) {
            own(entity, world.get<const Wallet>(entity).character);
        }
    }
    for (const auto& [entity, client_id] : changes) {
        world.add<engine_api::NetPrivateTo>(entity, engine_api::NetPrivateTo{.client_id = client_id});
    }
}

void show_item_notice(World& world, Entity body, std::string text) {
    const auto* current = world.try_get<const ItemNotice>(body);
    const std::uint32_t serial = (current == nullptr ? 0 : current->serial) + 1;
    world.add<ItemNotice>(body, ItemNotice{.text = std::move(text), .serial = serial});
}

void clear_item_notice(World& world, Entity body) {
    const auto* current = world.try_get<const ItemNotice>(body);
    if (current != nullptr && !current->text.empty()) {
        show_item_notice(world, body, {});
    }
}

std::expected<std::vector<ItemUid>, GameplayError> allocate_item_uids(World& world, std::uint64_t count) {
    auto& counter = world.init_resource<ItemUidCounter>();
    if (counter.next == 0) {
        counter.next = 1;
    }
    if (counter.next + count > counter.reserved_until) {
        if (auto* store = world.try_resource<engine_store::RecordStore>()) {
            const auto reserved = reserve_item_uids(*store, counter.next, count);
            if (!reserved) {
                return std::unexpected(reserved.error());
            }
            counter.next = reserved->start;
            counter.reserved_until = reserved->until;
        } else {
            counter.reserved_until = counter.next + std::max(count, item_uid_block);
        }
    }
    std::vector<ItemUid> uids;
    uids.reserve(count);
    for (std::uint64_t index = 0; index < count; ++index) {
        uids.push_back(ItemUid{.value = counter.next + index});
    }
    counter.next += count;
    return uids;
}

std::expected<void, GameplayError> apply_item_transaction(World& world, PlayerId player, ItemTransaction transaction) {
    // Containers touched: where changed items are now and where they go.
    std::vector<ContainerId> touched;
    const auto touch = [&touched](const ContainerId& id) {
        if (std::ranges::find(touched, id) == touched.end()) {
            touched.push_back(id);
        }
    };
    std::vector<ItemUid> changed;
    changed.reserve(transaction.put.size());
    for (const PlacedItem& placed : transaction.put) {
        changed.push_back(placed.item.uid);
    }
    changed.insert(changed.end(), transaction.remove.begin(), transaction.remove.end());
    for (const ItemUid uid : changed) {
        if (const auto placed = placed_item(world, uid)) {
            touch(placed->place.container);
        }
    }
    for (const PlacedItem& placed : transaction.put) {
        touch(placed.place.container);
    }
    engine_store::RecordBatch batch;
    std::vector<std::pair<ContainerId, Json>> written;
    for (const ContainerId& id : touched) {
        const std::optional<ItemContainer> container = container_of(world, id);
        if (!container) {
            return refusal("container " + id.value + " is not open");
        }
        if (!is_saved(container->kind)) {
            // Display copies (a shop's stock, the trade partner's offer) are never written.
            return refusal("the " + lowercase_ascii(container->title) + " only shows copies; nothing moved");
        }
        const auto entity = container_entity(world, id);
        const ContainerRecordSeen* seen = entity ? world.try_get<const ContainerRecordSeen>(*entity) : nullptr;
        if (seen == nullptr) {
            return refusal("container " + id.value + " was not opened from its record");
        }
        std::vector<PlacedItem> items = container_items(world, id);
        std::erase_if(items, [&](const PlacedItem& placed) {
            return std::ranges::find(changed, placed.item.uid) != changed.end();
        });
        for (const PlacedItem& placed : transaction.put) {
            if (placed.place.container == id) {
                items.push_back(placed);
            }
        }
        std::ranges::stable_sort(items, {}, [](const PlacedItem& placed) { return placed.item.uid; });
        Json data = container_record(items);
        batch.expect_unchanged(container_key(*container), seen->record)
            .put(container_key(*container), container_record_version, data);
        written.emplace_back(id, std::move(data));
    }
    for (ExtraRecordExpectation& expected : transaction.records.expect_unchanged) {
        batch.expect_unchanged(std::move(expected.key), std::move(expected.seen));
    }
    for (ExtraRecordPut& put : transaction.records.put) {
        batch.put(std::move(put.key), put.version, std::move(put.data));
    }
    for (engine_store::RecordKey& key : transaction.records.remove) {
        batch.remove(std::move(key));
    }
    auto* store = world.try_resource<engine_store::RecordStore>();
    if (store != nullptr && !batch.is_empty()) {
        if (const auto result = store->write(batch); !result) {
            const engine_store::RecordError& error = result.error();
            if (error.code == engine_store::RecordErrorCode::Conflict && error.key) {
                return refusal(changed_elsewhere(world, *error.key));
            }
            return refusal("the items could not be saved, nothing changed: " + error.message);
        }
        for (auto& [id, data] : written) {
            if (const auto entity = container_entity(world, id)) {
                world.add<ContainerRecordSeen>(
                    *entity, ContainerRecordSeen{.record = engine_store::StoredRecord{
                                                     .version = container_record_version, .data = std::move(data)}});
            }
        }
    }
    for (const ItemUid uid : transaction.remove) {
        remove_item_entity(world, uid);
    }
    for (PlacedItem& placed : transaction.put) {
        if (const auto entity = named_entity(world, item_entity_name(placed.item.uid))) {
            set_if_changed(world, *entity, placed.item);
            set_if_changed(world, *entity, placed.place);
        } else {
            spawn_item(world, std::move(placed), player);
        }
    }
    return {};
}

std::expected<std::vector<GridItem>, GameplayError> pack_into_record(World& world, std::span<const ContainerId> sources,
                                                                     const engine_store::RecordKey& target) {
    const ContainerId target_id{.value = "record/" + target.owner + "/" + target.part};
    std::vector<PlacedItem> packed;
    engine_store::RecordBatch batch;
    std::vector<ContainerId> emptied;
    for (const ContainerId& id : sources) {
        const auto entity = container_entity(world, id);
        if (!entity) {
            continue;
        }
        const auto* container = world.try_get<const ItemContainer>(*entity);
        if (container == nullptr) {
            return refusal(id.value + " has no container description");
        }
        const auto* seen = world.try_get<const ContainerRecordSeen>(*entity);
        if (seen == nullptr) {
            return refusal("container " + id.value + " was not opened from its record");
        }
        batch.expect_unchanged(container_key(*container), seen->record)
            .put(container_key(*container), container_record_version, container_record({}));
        for (PlacedItem& placed : container_items(world, id)) {
            const auto row = static_cast<std::uint32_t>(packed.size());
            packed.push_back(
                PlacedItem{.item = std::move(placed.item),
                           .place = ItemPlace{.container = target_id, .x = 0, .y = row, .rotated = false}});
        }
        emptied.push_back(id);
    }
    batch.expect_unchanged(target, std::nullopt).put(target, container_record_version, container_record(packed));
    if (auto* store = world.try_resource<engine_store::RecordStore>()) {
        if (const auto result = store->write(batch); !result) {
            return refusal("the items could not be moved to " + target.to_text() +
                           ", nothing changed: " + result.error().message);
        }
    }
    const engine_store::StoredRecord empty{.version = container_record_version, .data = container_record({})};
    for (const ContainerId& id : emptied) {
        for (const PlacedItem& placed : container_items(world, id)) {
            remove_item_entity(world, placed.item.uid);
        }
        if (const auto entity = container_entity(world, id)) {
            world.add<ContainerRecordSeen>(*entity, ContainerRecordSeen{.record = empty});
        }
    }
    std::vector<GridItem> items;
    items.reserve(packed.size());
    for (PlacedItem& placed : packed) {
        items.push_back(std::move(placed.item));
    }
    return items;
}

std::expected<void, GameplayError> move_item(World& world, PlayerId player, ItemUid uid, const ContainerId& to,
                                             std::uint32_t x, std::uint32_t y, bool rotated) {
    const auto body = playing_body(world, player);
    if (!body) {
        return refusal("you are not playing a character");
    }
    auto moving = placed_item(world, uid);
    if (!moving) {
        return refusal("there is no item " + std::to_string(uid.value));
    }
    const std::optional<ItemContainer> from = container_of(world, moving->place.container);
    if (!from) {
        return refusal("that item is not in an open container");
    }
    const std::optional<ItemContainer> target = container_of(world, to);
    if (!target) {
        return refusal(to.value + " is not open");
    }
    if (from->character != body->character.id || target->character != body->character.id) {
        return refusal("that is not your container");
    }
    if (is_shop(from->kind) && from->id != target->id) {
        // Buying: the shop's module decides it this tick (price, payment).
        write_message(
            world, ShopTakeRequested{
                       .player = player, .copy = uid, .from = from->id, .to = to, .x = x, .y = y, .rotated = rotated});
        return {};
    }
    if (!is_saved(from->kind) || !is_saved(target->kind)) {
        const ItemContainer& shown = is_saved(from->kind) ? *target : *from;
        return refusal("the " + lowercase_ascii(shown.title) + " only shows copies; nothing moved");
    }
    const std::vector<PlacedItem> to_items = container_items(world, to);
    const MoveContext context{.catalog = &world.resource<const GridItemCatalog>(),
                              .level = character_level(world, body->entity),
                              .in_safe_area = in_safe_area(world, body->entity)};
    auto outcome = plan_move(context, moving->item, *from, *target, to_items, x, y, rotated);
    if (!outcome) {
        return std::unexpected(std::move(outcome.error()));
    }
    ItemTransaction transaction;
    if (outcome->kind == MoveOutcome::Kind::Placed) {
        transaction.put.push_back(PlacedItem{.item = std::move(moving->item), .place = std::move(outcome->place)});
    } else {
        // plan_move only stacks onto an item of the target.
        PlacedItem stack =
            *std::ranges::find_if(to_items, [&](const PlacedItem& placed) { return placed.item.uid == outcome->into; });
        stack.item.quantity += outcome->amount;
        PlacedItem rest = std::move(*moving);
        rest.item.quantity -= outcome->amount;
        transaction.put.push_back(std::move(stack));
        if (rest.item.quantity == 0) {
            transaction.remove.push_back(rest.item.uid);
        } else {
            transaction.put.push_back(std::move(rest));
        }
    }
    return apply_item_transaction(world, player, std::move(transaction));
}

std::vector<GridItem> equipped_items(World& world, const CharacterId& character) {
    std::vector<GridItem> items;
    for (PlacedItem& placed : container_items(world, container_id(ContainerKind::Equipment, character))) {
        items.push_back(std::move(placed.item));
    }
    return items;
}

std::optional<GridItem> equipped_in(World& world, Entity body, EquipSlot slot) {
    const auto* playing = world.try_get<const PlayingCharacter>(body);
    if (playing == nullptr) {
        return std::nullopt;
    }
    const ContainerId id = container_id(ContainerKind::Equipment, playing->id);
    for (PlacedItem& placed : container_items(world, id)) {
        if (placed.place.x == equip_slot_index(slot)) {
            return std::move(placed.item);
        }
    }
    return std::nullopt;
}

std::optional<WieldedWeapon> wielded_weapon(World& world, Entity body) {
    std::optional<GridItem> item = equipped_in(world, body, EquipSlot::MainHand);
    if (!item) {
        return std::nullopt;
    }
    const ItemBase* base = world.resource<const GridItemCatalog>().base(item->base);
    if (base == nullptr || !base->weapon) {
        return std::nullopt;
    }
    return WieldedWeapon{.item = std::move(*item), .profile = *base->weapon};
}

bool holds_shield(World& world, Entity body) {
    const std::optional<GridItem> item = equipped_in(world, body, EquipSlot::OffHand);
    if (!item) {
        return false;
    }
    const ItemBase* base = world.resource<const GridItemCatalog>().base(item->base);
    return base != nullptr && base->shield;
}

bool is_authority(World& world) {
    return !world.resource<const engine_api::NetInputQueue>().accepting;
}

std::vector<PlayerCharacter> playing_characters(World& world) {
    std::vector<PlayerCharacter> found;
    world.for_each_named_in_name_order<const PlayerId, const PlayingCharacter>(
        [&](Entity entity, const PlayerId& player, const PlayingCharacter& character) {
            if (has_live_body(world, entity)) {
                found.push_back(PlayerCharacter{.player = player, .character = character});
            }
        });
    std::ranges::stable_sort(found, {}, [](const PlayerCharacter& playing) { return playing.character.id; });
    return found;
}

bool other_service_window_open(World& world, const CharacterId& character, ContainerKind own) {
    bool open = false;
    world.for_each_named_in_name_order<const ItemContainer>([&](Entity entity, const ItemContainer& container) {
        const ContainerKind kind = container.kind;
        const bool service = kind == ContainerKind::Chest || kind == ContainerKind::Loot ||
                             kind == ContainerKind::Vendor || kind == ContainerKind::Market ||
                             kind == ContainerKind::TradeView;
        if (service && kind != own && container.character == character && is_live(world, entity)) {
            open = true;
        }
    });
    return open;
}

std::optional<PlayerCharacter> playing_character_named(World& world, std::string_view name) {
    const std::string wanted = lowercase_ascii(name);
    for (PlayerCharacter& playing : playing_characters(world)) {
        if (lowercase_ascii(playing.character.name) == wanted) {
            return std::move(playing);
        }
    }
    return std::nullopt;
}

std::expected<void, GameplayError> open_container(World& world, ItemContainer container, PlayerId player) {
    auto read = read_container(world, container);
    if (!read) {
        return std::unexpected(std::move(read.error()));
    }
    spawn_container(world, std::move(container), player, std::move(read->record));
    for (PlacedItem& placed : read->items) {
        spawn_item(world, std::move(placed), player);
    }
    return {};
}

void keep_character_containers(World& world, ContainerKind kind,
                               const std::function<ItemContainer(const PlayingCharacter&)>& make) {
    if (!is_authority(world)) {
        return;
    }
    close_orphan_containers(world, kind);
    // One pass over the open containers of this kind, not a scan of every entity per player.
    std::set<ContainerId> open;
    world.for_each_named_in_name_order<const ItemContainer>([&](Entity entity, const ItemContainer& container) {
        if (container.kind == kind && is_live(world, entity) &&
            world.name_of(entity) == container_entity_name(container.id)) {
            open.insert(container.id);
        }
    });
    for (const PlayerCharacter& playing : playing_characters(world)) {
        if (open.contains(container_id(kind, playing.character.id))) {
            continue;
        }
        if (const auto opened = open_container(world, make(playing.character), playing.player); !opened) {
            log_error(std::string(word(kind)) + " of " + playing.character.id.value +
                      " cannot be opened: " + opened.error().message);
        }
    }
}

void close_orphan_containers(World& world, ContainerKind kind) {
    if (!is_authority(world)) {
        return;
    }
    std::set<CharacterId> playing;
    for (const PlayerCharacter& found : playing_characters(world)) {
        playing.insert(found.character.id);
    }
    std::vector<ContainerId> orphans;
    world.for_each_named_in_name_order<const ItemContainer>([&](Entity entity, const ItemContainer& container) {
        if (container.kind == kind && is_live(world, entity) && !playing.contains(container.character)) {
            orphans.push_back(container.id);
        }
    });
    for (const ContainerId& id : orphans) {
        remove_container(world, id);
    }
}

engine_api::CommandResult put_request(World& world, const engine_api::CommandArgs& args, std::string_view command,
                                      ContainerKind kind) {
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
    std::string line = std::string(command) + " " + std::to_string(*uid) + " " + std::to_string(*x) + " " +
                       std::to_string(*y) + " " + std::to_string(*rotated);
    if (!route_request(world, std::move(line))) {
        return engine_api::CommandOutcome::proceed();
    }
    const auto player = actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto body = playing_body(world, *player);
    if (!body) {
        return refused(world, args, "you are not playing a character");
    }
    const ContainerId to = container_id(kind, body->character.id);
    const auto moved = move_item(world, *player, ItemUid{.value = *uid}, to, *x, *y, *rotated == 1);
    if (moved) {
        clear_item_notice(world, body->entity);
    } else {
        show_item_notice(world, body->entity, moved.error().message);
    }
    return engine_api::CommandOutcome::proceed();
}

std::expected<std::vector<ItemUid>, GameplayError> add_to_container(World& world, PlayerId player,
                                                                    const ContainerId& to, NewItems items,
                                                                    ExtraRecords records) {
    const std::optional<ItemContainer> container = container_of(world, to);
    if (!container) {
        return refusal(to.value + " is not open");
    }
    if (container->layout.kind != ContainerLayout::Kind::Grid) {
        return refusal("the " + lowercase_ascii(container->title) + " takes no new items");
    }
    const std::uint32_t columns = container->layout.columns;
    const std::uint32_t rows = container->layout.rows;
    const std::string full = "the " + lowercase_ascii(container->title) + " is full";
    const auto& catalog = world.resource<const GridItemCatalog>();
    std::vector<PlacedItem> held = container_items(world, to);
    std::vector<PlacedItem> put;
    // Places first (with placeholder uids), uids once everything fits.
    std::vector<ItemPlace> unique_places;
    for (std::size_t index = 0; index < items.unique.size(); ++index) {
        const GridItem& item = items.unique[index];
        const std::optional<GridSpot> spot = first_free_spot(columns, rows, held, item.size);
        if (!spot) {
            return refusal(full);
        }
        const ItemPlace place{.container = to, .x = spot->at.x, .y = spot->at.y, .rotated = spot->rotated};
        GridItem taken = item;
        taken.uid = ItemUid{.value = std::numeric_limits<std::uint64_t>::max() - index};
        held.push_back(PlacedItem{.item = std::move(taken), .place = place});
        unique_places.push_back(place);
    }
    std::vector<NewStack> new_stacks;
    const ItemBase* stack_base = nullptr;
    if (items.stack) {
        stack_base = catalog.base(items.stack->base);
        if (stack_base == nullptr) {
            return refusal("unknown item `" + items.stack->base + "`");
        }
        auto plan = plan_stack_add(columns, rows, held, items.stack->base, stack_base->size, stack_base->max_stack,
                                   items.stack->quantity);
        if (!plan) {
            return refusal(full);
        }
        put = std::move(plan->grown);
        new_stacks = std::move(plan->new_stacks);
    }
    auto uids = allocate_item_uids(world, unique_places.size() + new_stacks.size());
    if (!uids) {
        return std::unexpected(std::move(uids.error()));
    }
    std::size_t fresh = 0;
    for (std::size_t index = 0; index < items.unique.size(); ++index) {
        GridItem item = std::move(items.unique[index]);
        item.uid = (*uids)[fresh++];
        put.push_back(PlacedItem{.item = std::move(item), .place = std::move(unique_places[index])});
    }
    if (stack_base != nullptr) {
        const std::string rarity = catalog.rarities.empty() ? std::string() : catalog.rarities.front().id;
        for (const NewStack& stack : new_stacks) {
            put.push_back(PlacedItem{
                .item = GridItem{.uid = (*uids)[fresh++],
                                 .base = stack_base->id,
                                 .rarity = rarity,
                                 .affixes = {},
                                 .level_requirement = 0,
                                 .quantity = stack.quantity,
                                 .size = stack_base->size},
                .place = ItemPlace{.container = to, .x = stack.at.x, .y = stack.at.y, .rotated = stack.rotated}});
        }
    }
    ItemTransaction transaction{.put = std::move(put), .remove = {}, .records = std::move(records)};
    if (auto applied = apply_item_transaction(world, player, std::move(transaction)); !applied) {
        return std::unexpected(std::move(applied.error()));
    }
    return std::move(*uids);
}

}  // namespace retreat::gameplay_api
