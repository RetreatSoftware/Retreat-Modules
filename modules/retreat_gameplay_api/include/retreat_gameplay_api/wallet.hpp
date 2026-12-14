// The safe balance and service spots (port of `wallet.rs`). Gold found is a carried item until it is deposited into
// the account's safe balance in the city. The `wallet` module owns Wallet. ServiceSpots are map data: places in the
// world where a service is used (the town chest, the deposit counter), each a kind and a radius.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/account.hpp"

namespace retreat::gameplay_api {

// The safe balance of a playing character's account, shown for that character (on its entity `wallet_<character>`;
// shared, private to the owner).
struct Wallet {
    CharacterId character;
    std::uint64_t balance = 0;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.wallet"};
    static void net_fields(auto& self, auto&& field) {
        field("character", self.character);
        field("balance", self.balance);
    }
    [[nodiscard]] bool operator==(const Wallet&) const = default;
};

// The entity name of a character's wallet.
[[nodiscard]] inline std::string wallet_entity_name(const CharacterId& character) {
    return "wallet_" + character.value;
}

// A place where a service is used.
struct ServiceSpot {
    // What is used there (`town_chest`, `deposit`): the module of that service looks for its kind.
    std::string kind;
    // Where (feet height), and how near a character's feet must be.
    Vec3 position;
    float radius = 0.0F;
    [[nodiscard]] bool operator==(const ServiceSpot&) const = default;
};

// Every service spot of the loaded map (a resource, map data).
struct ServiceSpots {
    std::vector<ServiceSpot> spots;

    // Whether `feet` is within reach of a spot of `kind` (horizontal distance).
    [[nodiscard]] bool near(std::string_view kind, Vec3 feet) const;
};

}  // namespace retreat::gameplay_api
