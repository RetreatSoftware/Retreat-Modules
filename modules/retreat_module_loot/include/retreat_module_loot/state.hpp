// A pickup's rolled-back and replicated state; where it is is its NetPose (port of state.rs).
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/item.hpp"

namespace retreat::modules_loot {

// Where a pickup comes from. Make one with spot() or drop().
struct PickupOrigin {
    enum class Kind : std::uint8_t {
        Spot,  // of a spot of the map; there while no time is left until it is
        Drop   // what a player lost; gone when no time is left
    };
    Kind kind = Kind::Drop;
    // The spot's kind; empty for a drop.
    std::string spot_kind;
    // Until a spot's pickup is there, or until a drop is gone.
    std::uint32_t ticks_left = 0;

    [[nodiscard]] static PickupOrigin spot(std::string spot_kind) {
        return PickupOrigin{.kind = Kind::Spot, .spot_kind = std::move(spot_kind), .ticks_left = 0};
    }
    [[nodiscard]] static PickupOrigin drop(std::uint32_t ticks_left) {
        return PickupOrigin{.kind = Kind::Drop, .spot_kind = {}, .ticks_left = ticks_left};
    }
    static void net_fields(auto& self, auto&& field) {
        field("kind", self.kind);
        field("spot_kind", self.spot_kind);
        field("ticks_left", self.ticks_left);
    }
    [[nodiscard]] bool operator==(const PickupOrigin&) const = default;
};

// On every pickup entity.
struct Pickup {
    std::vector<gameplay_api::ItemStack> contents;
    PickupOrigin origin;

    // Whether it can be seen and taken.
    [[nodiscard]] bool is_there() const {
        return origin.kind != PickupOrigin::Kind::Spot || origin.ticks_left == 0;
    }

    static constexpr engine_api::NetStateInfo net{.id = "loot.pickup"};
    static void net_fields(auto& self, auto&& field) {
        field("contents", self.contents);
        field("origin", self.origin);
    }
    [[nodiscard]] bool operator==(const Pickup&) const = default;
};

}  // namespace retreat::modules_loot
