// The module's replicated state (shared: every machine counts it).
#pragma once

#include <cstdint>
#include <string>

#include "retreat_coresdk_math/vec3.hpp"
#include "retreat_engine_api/net_state.hpp"

namespace retreat::modules_entry_portals {

// The last refusal of a portal for this character (on its body; shared). `serial` grows with each, so the same text
// twice shows twice.
struct PortalNotice {
    std::string text{};
    std::uint32_t serial = 0;

    static constexpr engine_api::NetStateInfo net{.id = "entry_portals.notice"};
    static void net_fields(auto& self, auto&& field) {
        field("text", self.text);
        field("serial", self.serial);
    }
    [[nodiscard]] bool operator==(const PortalNotice&) const = default;
};

// On a character that just arrived (shared): it may still leave through the entrance for `ticks_left` more ticks (the
// user's 5 s, placeholder). Counted on every machine.
struct WayOut {
    std::uint32_t ticks_left = 0;

    static constexpr engine_api::NetStateInfo net{.id = "entry_portals.way_out"};
    static void net_fields(auto& self, auto&& field) {
        field("ticks_left", self.ticks_left);
    }
    [[nodiscard]] bool operator==(const WayOut&) const = default;
};

// On every playing body (shared, given at 0 where the game is decided): its portal trips so far and where the last one
// arrived (feet).
struct PortalTrips {
    std::uint32_t trips = 0;
    coresdk_math::Vec3 last_arrival{};

    static constexpr engine_api::NetStateInfo net{.id = "entry_portals.trips"};
    static void net_fields(auto& self, auto&& field) {
        field("trips", self.trips);
        field("last_arrival", self.last_arrival);
    }
    [[nodiscard]] bool operator==(const PortalTrips&) const = default;
};

}  // namespace retreat::modules_entry_portals
