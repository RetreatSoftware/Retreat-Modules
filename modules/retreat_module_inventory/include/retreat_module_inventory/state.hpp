// The module's own rolled-back state (port of the ItemUses of sounds.rs).
#pragma once

#include <cstdint>

#include "retreat_engine_api/net_state.hpp"

namespace retreat::modules_inventory {

// On every player: how many items it used, so each use has its own sound id.
struct ItemUses {
    std::uint32_t count = 0;

    static constexpr engine_api::NetStateInfo net{.id = "inventory.uses"};
    static void net_fields(auto& self, auto&& field) {
        field("count", self.count);
    }
    [[nodiscard]] bool operator==(const ItemUses&) const = default;
};

}  // namespace retreat::modules_inventory
