// A listing's record and the sale rules (port of `listing.rs`; pure).
#include <charconv>
#include <string>
#include <utility>

#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_module_market/module.hpp"

namespace retreat::modules_market {

namespace {

using engine_store::Json;
using gameplay_api::ContainerId;
using gameplay_api::ItemUid;

// The container id the contract format is written and read with; it is not saved.
ContainerId listing_container() {
    return ContainerId{.value = "market"};
}

}  // namespace

std::string market_record_owner(const gameplay_api::GameWorld& world) {
    return "market/" + world.id;
}

std::string listing_part(ItemUid uid) {
    return "l" + std::to_string(uid.value);
}

std::optional<ItemUid> listing_uid(std::string_view part) {
    if (!part.starts_with('l')) {
        return std::nullopt;
    }
    part.remove_prefix(1);
    ItemUid uid;
    const auto [end, error] = std::from_chars(part.data(), part.data() + part.size(), uid.value);
    if (error != std::errc{} || end != part.data() + part.size()) {
        return std::nullopt;
    }
    return uid;
}

Json listing_record(const Listing& listing) {
    const gameplay_api::PlacedItem placed{
        .item = listing.item,
        .place = gameplay_api::ItemPlace{.container = listing_container(), .x = 0, .y = 0, .rotated = false}};
    Json data = gameplay_api::container_record({&placed, 1});
    data["seller_account"] = listing.seller_account.value;
    data["seller_character"] = listing.seller_character.value;
    data["seller_name"] = listing.seller_name;
    data["price"] = listing.price;
    data["expires_at"] = listing.expires_at;
    return data;
}

std::expected<Listing, std::string> listing_from_record(const Json& data) {
    auto items = gameplay_api::items_from_record(data, listing_container());
    if (!items) {
        return std::unexpected(items.error().message);
    }
    if (items->empty()) {
        return std::unexpected("the listing holds no item");
    }
    Listing listing;
    listing.item = std::move(items->front().item);
    for (const auto& [key, out] :
         {std::pair<const char*, std::string*>{"seller_account", &listing.seller_account.value},
          {"seller_character", &listing.seller_character.value},
          {"seller_name", &listing.seller_name}}) {
        if (!data.contains(key) || !data.at(key).is_string()) {
            return std::unexpected(std::string("the listing has no `") + key + "`");
        }
        *out = data.at(key).get<std::string>();
    }
    for (const auto& [key, out] :
         {std::pair<const char*, std::uint64_t*>{"price", &listing.price}, {"expires_at", &listing.expires_at}}) {
        if (!data.contains(key) || !data.at(key).is_number_unsigned()) {
            return std::unexpected(std::string("the listing has no `") + key + "` number");
        }
        *out = data.at(key).get<std::uint64_t>();
    }
    return listing;
}

std::uint64_t listing_fee(std::uint64_t price, std::uint64_t fee_percent) {
    const std::uint64_t product = price * fee_percent;
    return product / 100 + (product % 100 != 0 ? 1 : 0);
}

bool listing_offered(const Listing& listing, std::uint64_t now) {
    return now < listing.expires_at;
}

}  // namespace retreat::modules_market
