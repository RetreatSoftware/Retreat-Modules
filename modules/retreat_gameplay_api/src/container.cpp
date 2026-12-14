#include "retreat_gameplay_api/container.hpp"

#include <algorithm>
#include <limits>

namespace retreat::gameplay_api {

namespace {

// Sums in 64 bits: a cell from a command can be near the u32 limit.
bool overlaps(UVec2 a, UVec2 a_size, UVec2 b, UVec2 b_size) {
    const auto before = [](std::uint32_t start, std::uint32_t other, std::uint32_t other_size) {
        return std::uint64_t{start} < std::uint64_t{other} + other_size;
    };
    return before(a.x, b.x, b_size.x) && before(b.x, a.x, a_size.x) && before(a.y, b.y, b_size.y) &&
           before(b.y, a.y, a_size.y);
}

bool inside(std::uint32_t columns, std::uint32_t rows, UVec2 at, UVec2 size) {
    return std::uint64_t{at.x} + size.x <= columns && std::uint64_t{at.y} + size.y <= rows;
}

bool overlaps_item(const PlacedItem& other, UVec2 at, UVec2 size) {
    return overlaps(at, size, UVec2{other.place.x, other.place.y}, placed_size(other.item.size, other.place.rotated));
}

std::unexpected<GameplayError> refusal(std::string message) {
    return std::unexpected(invalid_data(std::move(message)));
}

}  // namespace

std::string lowercase_ascii(std::string_view text) {
    std::string result(text);
    for (char& c : result) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return result;
}

bool is_carried(ContainerKind kind) {
    return kind == ContainerKind::Bag || kind == ContainerKind::Equipment || kind == ContainerKind::TradeOffer;
}

bool is_saved(ContainerKind kind) {
    return kind != ContainerKind::Vendor && kind != ContainerKind::Market && kind != ContainerKind::TradeView;
}

bool is_shop(ContainerKind kind) {
    return kind == ContainerKind::Vendor || kind == ContainerKind::Market;
}

std::string_view word(ContainerKind kind) {
    switch (kind) {
        case ContainerKind::Bag:
            return "bag";
        case ContainerKind::Equipment:
            return "equipment";
        case ContainerKind::Chest:
            return "chest";
        case ContainerKind::Loot:
            return "loot";
        case ContainerKind::Vendor:
            return "vendor";
        case ContainerKind::Market:
            return "market";
        case ContainerKind::TradeOffer:
            return "trade_offer";
        case ContainerKind::TradeView:
            return "trade_view";
    }
    return "";
}

ContainerId container_id(ContainerKind kind, const CharacterId& character) {
    return ContainerId{.value = std::string(word(kind)) + "/" + character.value};
}

std::string container_entity_name(const ContainerId& id) {
    std::string name = "container_" + id.value;
    std::ranges::replace(name, '/', '_');
    return name;
}

UVec2 placed_size(UVec2 size, bool rotated) {
    return rotated ? UVec2{size.y, size.x} : size;
}

std::vector<const PlacedItem*> items_under(std::span<const PlacedItem> items, ItemUid ignore, UVec2 at, UVec2 size) {
    std::vector<const PlacedItem*> under;
    for (const PlacedItem& other : items) {
        if (other.item.uid != ignore && overlaps_item(other, at, size)) {
            under.push_back(&other);
        }
    }
    return under;
}

bool fits_in_grid(std::uint32_t columns, std::uint32_t rows, std::span<const PlacedItem> items, ItemUid ignore,
                  UVec2 at, UVec2 size) {
    return inside(columns, rows, at, size) && items_under(items, ignore, at, size).empty();
}

std::optional<GridSpot> first_free_spot(std::uint32_t columns, std::uint32_t rows, std::span<const PlacedItem> items,
                                        UVec2 size) {
    for (const bool rotated : {false, true}) {
        const UVec2 turned = placed_size(size, rotated);
        for (std::uint32_t y = 0; y < rows; ++y) {
            for (std::uint32_t x = 0; x < columns; ++x) {
                const UVec2 at{x, y};
                // Nothing is ignored: every listed item takes its cells.
                if (inside(columns, rows, at, turned) && std::ranges::none_of(items, [&](const PlacedItem& other) {
                        return overlaps_item(other, at, turned);
                    })) {
                    return GridSpot{.at = at, .rotated = rotated};
                }
            }
        }
        if (turned.x == turned.y) {
            break;
        }
    }
    return std::nullopt;
}

std::expected<void, GameplayError> check_equip(const GridItemCatalog& catalog, const GridItem& item, EquipSlot slot,
                                               std::span<const PlacedItem> equipped, std::uint32_t level) {
    const ItemBase* base = catalog.base(item.base);
    if (base == nullptr) {
        return refusal("unknown item `" + item.base + "`");
    }
    const std::string slot_name = lowercase_ascii(label(slot));
    if (std::ranges::find(base->slots, slot) == base->slots.end()) {
        return refusal(base->name + " cannot be worn in the " + slot_name + " slot");
    }
    if (level < item.level_requirement) {
        return refusal(base->name + " needs level " + std::to_string(item.level_requirement) + " (you are level " +
                       std::to_string(level) + ")");
    }
    const auto in_slot = [&](EquipSlot wanted) -> const PlacedItem* {
        const auto found = std::ranges::find_if(equipped, [&](const PlacedItem& other) {
            return other.item.uid != item.uid && other.place.x == equip_slot_index(wanted);
        });
        return found == equipped.end() ? nullptr : &*found;
    };
    if (const PlacedItem* other = in_slot(slot)) {
        const ItemBase* held = catalog.base(other->item.base);
        return refusal("the " + slot_name + " slot holds " + (held == nullptr ? std::string("an item") : held->name) +
                       "; take it off first");
    }
    if (base->two_handed && in_slot(EquipSlot::OffHand) != nullptr) {
        return refusal(base->name + " needs both hands; empty the off hand first");
    }
    if (slot == EquipSlot::OffHand) {
        if (const PlacedItem* main = in_slot(EquipSlot::MainHand)) {
            const ItemBase* held = catalog.base(main->item.base);
            if (held != nullptr && held->two_handed) {
                return refusal("the main hand holds a two-handed item");
            }
        }
    }
    return {};
}

std::expected<MoveOutcome, GameplayError> plan_move(const MoveContext& context, const GridItem& item,
                                                    const ItemContainer& from, const ItemContainer& to,
                                                    std::span<const PlacedItem> to_items, std::uint32_t x,
                                                    std::uint32_t y, bool rotated) {
    for (const ItemContainer* container : {&from, &to}) {
        if (container->only_in_safe_area && !context.in_safe_area) {
            return refusal("the " + lowercase_ascii(container->title) + " can only be used in the city");
        }
    }
    if (to.layout.kind == ContainerLayout::Kind::Equipment) {
        const std::optional<EquipSlot> slot = equip_slot_from_index(x);
        if (!slot) {
            return refusal("there is no slot " + std::to_string(x));
        }
        if (auto allowed = check_equip(*context.catalog, item, *slot, to_items, context.level); !allowed) {
            return std::unexpected(std::move(allowed.error()));
        }
        return MoveOutcome::placed(ItemPlace{.container = to.id, .x = x, .y = 0, .rotated = false});
    }
    const UVec2 at{x, y};
    const UVec2 size = placed_size(item.size, rotated);
    const std::vector<const PlacedItem*> under = items_under(to_items, item.uid, at, size);
    const ItemBase* base = context.catalog->base(item.base);
    const std::uint32_t max_stack = base == nullptr ? 1 : base->max_stack;
    if (under.size() == 1 && under.front()->item.base == item.base && max_stack > 1) {
        const PlacedItem& only = *under.front();
        const std::uint32_t room = max_stack - std::min(max_stack, only.item.quantity);
        if (room == 0) {
            return refusal("that stack is full");
        }
        return MoveOutcome::stacked(only.item.uid, std::min(room, item.quantity));
    }
    if (!fits_in_grid(to.layout.columns, to.layout.rows, to_items, item.uid, at, size)) {
        return refusal("it does not fit there in the " + lowercase_ascii(to.title));
    }
    return MoveOutcome::placed(ItemPlace{.container = to.id, .x = x, .y = y, .rotated = rotated});
}

ArrangedItems arrange_items(std::span<const GridItem> items, std::uint32_t columns, std::uint32_t min_rows,
                            std::uint32_t max_rows) {
    std::uint32_t rows = std::max(min_rows, 1U);
    while (true) {
        std::vector<PlacedItem> placed;
        ArrangedItems result{.rows = rows, .items = {}};
        bool fits = true;
        for (const GridItem& item : items) {
            const std::optional<GridSpot> spot = first_free_spot(columns, rows, placed, item.size);
            if (!spot) {
                fits = false;
                break;
            }
            placed.push_back(PlacedItem{
                .item = item,
                .place = ItemPlace{.container = {}, .x = spot->at.x, .y = spot->at.y, .rotated = spot->rotated}});
            result.items.push_back(ArrangedItem{.item = item, .at = spot->at, .rotated = spot->rotated});
        }
        if (fits || rows >= max_rows) {
            return result;
        }
        ++rows;
    }
}

std::optional<StackPlan> plan_stack_add(std::uint32_t columns, std::uint32_t rows, std::span<const PlacedItem> items,
                                        std::string_view base, UVec2 size, std::uint32_t max_stack,
                                        std::uint32_t quantity) {
    max_stack = std::max(max_stack, 1U);
    std::uint32_t left = quantity;
    StackPlan plan;
    std::vector<const PlacedItem*> stacks;
    for (const PlacedItem& placed : items) {
        if (placed.item.base == base) {
            stacks.push_back(&placed);
        }
    }
    std::ranges::stable_sort(stacks, {}, [](const PlacedItem* placed) { return placed->item.uid; });
    for (const PlacedItem* stack : stacks) {
        if (left == 0) {
            break;
        }
        const std::uint32_t room = std::min(max_stack - std::min(max_stack, stack->item.quantity), left);
        if (room > 0) {
            PlacedItem more = *stack;
            more.item.quantity += room;
            left -= room;
            plan.grown.push_back(std::move(more));
        }
    }
    std::vector<PlacedItem> taken(items.begin(), items.end());
    while (left > 0) {
        const std::optional<GridSpot> spot = first_free_spot(columns, rows, taken, size);
        if (!spot) {
            return std::nullopt;
        }
        const std::uint32_t amount = std::min(left, max_stack);
        left -= amount;
        plan.new_stacks.push_back(NewStack{.at = spot->at, .rotated = spot->rotated, .quantity = amount});
        // Occupy the spot for the next stack (a uid no real item has).
        PlacedItem placeholder;
        placeholder.item.uid = ItemUid{.value = std::numeric_limits<std::uint64_t>::max() - plan.new_stacks.size()};
        placeholder.item.size = size;
        placeholder.place.x = spot->at.x;
        placeholder.place.y = spot->at.y;
        placeholder.place.rotated = spot->rotated;
        taken.push_back(std::move(placeholder));
    }
    return plan;
}

}  // namespace retreat::gameplay_api
