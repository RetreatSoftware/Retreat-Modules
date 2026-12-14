#include "retreat_gameplay_api/economy.hpp"

#include <algorithm>
#include <tuple>
#include <utility>

#include "retreat_engine_api/retired.hpp"
#include "retreat_gameplay_api/wallet.hpp"

namespace retreat::gameplay_api {

namespace {

using engine_api::Entity;
using engine_api::World;

struct DisplayUidCounter {
    std::uint64_t next = 0;
};

std::unexpected<GameplayError> refusal(std::string message) {
    return std::unexpected(invalid_data(std::move(message)));
}

template <class T>
void append(std::vector<T>& to, std::vector<T>& from) {
    for (T& item : from) {
        to.push_back(std::move(item));
    }
}

}  // namespace

engine_store::RecordKey balance_key(const AccountId& account) {
    return engine_store::RecordKey{.owner = account_record_owner(account), .part = std::string(balance_record_part)};
}

engine_store::RecordKey town_chest_key(const AccountId& account) {
    return engine_store::RecordKey{.owner = account_record_owner(account), .part = std::string(town_chest_record_part)};
}

std::expected<BalanceRead, GameplayError> read_balance(World& world, const AccountId& account) {
    const engine_store::RecordStore* store = world.try_resource<engine_store::RecordStore>();
    if (store == nullptr) {
        return BalanceRead{};
    }
    const engine_store::RecordKey key = balance_key(account);
    auto record = store->read(key);
    if (!record) {
        return refusal(record.error().message);
    }
    if (!*record) {
        return BalanceRead{};
    }
    if (const auto version = (*record)->check_not_newer_than(key, balance_record_version); !version) {
        return refusal(version.error().message);
    }
    const engine_store::Json& data = (*record)->data;
    const bool has_number = data.is_object() && data.contains("balance") && data.at("balance").is_number_integer() &&
                            (data.at("balance").is_number_unsigned() || data.at("balance").get<std::int64_t>() >= 0);
    if (!has_number) {
        return refusal(key.owner + ": no `balance` number");
    }
    const auto balance = data.at("balance").get<std::uint64_t>();
    return BalanceRead{.balance = balance, .record = std::move(*record)};
}

engine_store::Json balance_record(std::uint64_t balance) {
    engine_store::Json record = engine_store::Json::object();
    record["balance"] = balance;
    return record;
}

ExtraRecords balance_change(const AccountId& account, std::optional<engine_store::StoredRecord> seen,
                            std::uint64_t balance) {
    ExtraRecords records;
    records.put.push_back(ExtraRecordPut{
        .key = balance_key(account), .version = balance_record_version, .data = balance_record(balance)});
    records.expect_unchanged.push_back(ExtraRecordExpectation{.key = balance_key(account), .seen = std::move(seen)});
    return records;
}

void show_balance(World& world, const AccountId& account, std::uint64_t balance) {
    for (const PlayerCharacter& playing : playing_characters(world)) {
        if (playing.character.account != account) {
            continue;
        }
        if (const auto entity = named_entity(world, wallet_entity_name(playing.character.id))) {
            if (auto* wallet = world.try_get<Wallet>(*entity)) {
                wallet->balance = balance;
            }
        }
    }
}

std::optional<GoldTaken> take_gold(std::span<const PlacedItem> bag, std::string_view gold_base, std::uint64_t amount) {
    if (carried_gold(bag, gold_base) < amount) {
        return std::nullopt;
    }
    std::vector<const PlacedItem*> stacks;
    for (const PlacedItem& placed : bag) {
        if (placed.item.base == gold_base) {
            stacks.push_back(&placed);
        }
    }
    std::ranges::stable_sort(
        stacks, {}, [](const PlacedItem* placed) { return std::tuple(placed->item.quantity, placed->item.uid); });
    std::uint64_t left = amount;
    GoldTaken taken;
    for (const PlacedItem* stack : stacks) {
        if (left == 0) {
            break;
        }
        const std::uint64_t quantity = stack->item.quantity;
        if (quantity <= left) {
            taken.removed.push_back(stack->item.uid);
            left -= quantity;
        } else {
            PlacedItem shrunk = *stack;
            shrunk.item.quantity = static_cast<std::uint32_t>(quantity - left);
            taken.shrunk.push_back(std::move(shrunk));
            left = 0;
        }
    }
    return taken;
}

std::uint64_t carried_gold(std::span<const PlacedItem> bag, std::string_view gold_base) {
    std::uint64_t total = 0;
    for (const PlacedItem& placed : bag) {
        if (placed.item.base == gold_base) {
            total += placed.item.quantity;
        }
    }
    return total;
}

std::optional<PaymentSplit> split_payment(std::uint64_t price, std::uint64_t carried, std::uint64_t balance) {
    const std::uint64_t from_carried = std::min(price, carried);
    const std::uint64_t from_balance = price - from_carried;
    if (from_balance > balance) {
        return std::nullopt;
    }
    return PaymentSplit{.from_carried = from_carried, .from_balance = from_balance};
}

std::expected<Payment, GameplayError> pay_gold(World& world, const PlayingCharacter& payer, std::uint64_t price,
                                               std::string_view gold_base) {
    const std::vector<PlacedItem> bag = container_items(world, container_id(ContainerKind::Bag, payer.id));
    const std::uint64_t carried = carried_gold(bag, gold_base);
    auto read = read_balance(world, payer.account);
    if (!read) {
        return std::unexpected(std::move(read.error()));
    }
    const auto split = split_payment(price, carried, read->balance);
    if (!split) {
        return refusal("that costs " + std::to_string(price) + " gold; you have " + std::to_string(carried) +
                       " carried and " + std::to_string(read->balance) + " safe");
    }
    Payment payment;
    // The split is within what is carried, so there is a plan.
    payment.taken = take_gold(bag, gold_base, split->from_carried).value_or(GoldTaken{});
    if (split->from_balance > 0) {
        const std::uint64_t left = read->balance - split->from_balance;
        payment.records = balance_change(payer.account, std::move(read->record), left);
        payment.new_balance = left;
    }
    return payment;
}

void merge_records(ExtraRecords& records, ExtraRecords more) {
    append(records.put, more.put);
    append(records.expect_unchanged, more.expect_unchanged);
    append(records.remove, more.remove);
}

std::expected<std::optional<std::uint64_t>, GameplayError> buy_into_bag(World& world, PlayerId player,
                                                                        const PlayingCharacter& buyer,
                                                                        Purchase purchase) {
    const ContainerId bag_id = container_id(ContainerKind::Bag, buyer.id);
    const std::optional<ItemContainer> bag = container_of(world, bag_id);
    if (!bag) {
        return refusal("your bag is not open");
    }
    if (bag->layout.kind != ContainerLayout::Kind::Grid) {
        return refusal("your bag is not a grid");
    }
    const std::uint32_t columns = bag->layout.columns;
    const std::uint32_t rows = bag->layout.rows;
    std::vector<PlacedItem> remaining = container_items(world, bag_id);
    auto payment = pay_gold(world, buyer, purchase.price, purchase.gold_base);
    if (!payment) {
        return std::unexpected(std::move(payment.error()));
    }
    ExtraRecords records = std::move(purchase.also);
    merge_records(records, std::move(payment->records));
    std::vector<PlacedItem> put = std::move(payment->taken.shrunk);
    std::vector<ItemUid> remove = std::move(payment->taken.removed);
    std::erase_if(remaining,
                  [&](const PlacedItem& placed) { return std::ranges::find(remove, placed.item.uid) != remove.end(); });
    const UVec2 size = purchase.item.size;
    std::optional<GridSpot> spot;
    if (purchase.at) {
        const UVec2 at{purchase.at->x, purchase.at->y};
        if (fits_in_grid(columns, rows, remaining, purchase.item.uid, at, placed_size(size, purchase.at->rotated))) {
            spot = GridSpot{.at = at, .rotated = purchase.at->rotated};
        }
    }
    if (!spot) {
        spot = first_free_spot(columns, rows, remaining, size);
    }
    if (!spot) {
        return refusal("your bag is full");
    }
    put.push_back(PlacedItem{
        .item = std::move(purchase.item),
        .place = ItemPlace{.container = bag_id, .x = spot->at.x, .y = spot->at.y, .rotated = spot->rotated}});
    ItemTransaction transaction{.put = std::move(put), .remove = std::move(remove), .records = std::move(records)};
    if (auto applied = apply_item_transaction(world, player, std::move(transaction)); !applied) {
        return std::unexpected(std::move(applied.error()));
    }
    if (payment->new_balance) {
        show_balance(world, buyer.account, *payment->new_balance);
    }
    return payment->new_balance;
}

UVec2 chest_place_below(std::span<const PlacedItem> items) {
    std::uint32_t bottom = 0;
    for (const PlacedItem& placed : items) {
        bottom = std::max(bottom, placed.place.y + placed_size(placed.item.size, placed.place.rotated).y);
    }
    return UVec2{0, bottom};
}

std::expected<void, GameplayError> deliver_to_town_chest(World& world, PlayerId player, const AccountId& account,
                                                         GridItem item, ExtraRecords also) {
    const engine_store::RecordKey key = town_chest_key(account);
    std::optional<ContainerId> open;
    world.for_each_named_in_name_order<const ItemContainer>([&](Entity entity, const ItemContainer& container) {
        if (!open && !world.has<engine_api::RetiredEntity>(entity) && !world.has<engine_api::RemoveNetEntity>(entity) &&
            container_key(container) == key) {
            open = container.id;
        }
    });
    if (open) {
        const std::vector<PlacedItem> items = container_items(world, *open);
        const UVec2 at = chest_place_below(items);
        ItemTransaction transaction;
        transaction.put.push_back(PlacedItem{
            .item = std::move(item), .place = ItemPlace{.container = *open, .x = at.x, .y = at.y, .rotated = false}});
        transaction.records = std::move(also);
        return apply_item_transaction(world, player, std::move(transaction));
    }
    const engine_store::RecordStore* store = world.try_resource<engine_store::RecordStore>();
    if (store == nullptr) {
        return refusal("this app has no records");
    }
    auto seen = store->read(key);
    if (!seen) {
        return refusal(seen.error().message);
    }
    const ContainerId chest{.value = "chest"};
    std::vector<PlacedItem> items;
    if (*seen) {
        auto saved = items_from_record((*seen)->data, chest);
        if (!saved) {
            return std::unexpected(std::move(saved.error()));
        }
        items = std::move(*saved);
    }
    const UVec2 at = chest_place_below(items);
    const ItemUid uid = item.uid;
    items.push_back(PlacedItem{.item = std::move(item),
                               .place = ItemPlace{.container = chest, .x = at.x, .y = at.y, .rotated = false}});
    std::ranges::stable_sort(items, {}, [](const PlacedItem& placed) { return placed.item.uid; });
    ExtraRecords records;
    records.put.push_back(
        ExtraRecordPut{.key = key, .version = container_record_version, .data = container_record(items)});
    records.expect_unchanged.push_back(ExtraRecordExpectation{.key = key, .seen = std::move(*seen)});
    merge_records(records, std::move(also));
    ItemTransaction transaction;
    // An item in a container here leaves it in the same batch.
    if (placed_item(world, uid)) {
        transaction.remove.push_back(uid);
    }
    transaction.records = std::move(records);
    return apply_item_transaction(world, player, std::move(transaction));
}

ItemUid allocate_display_uid(World& world) {
    auto& counter = world.init_resource<DisplayUidCounter>();
    return ItemUid{.value = display_uid_base + counter.next++};
}

}  // namespace retreat::gameplay_api
