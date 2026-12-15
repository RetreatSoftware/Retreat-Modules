// The module's replicated state (shared: every machine counts it).
#pragma once

#include <cstdint>
#include <string>

#include "retreat_coresdk_math/vec3.hpp"
#include "retreat_engine_api/net_state.hpp"

namespace retreat::modules_extraction_portals {

// An open extraction portal (shared, with NetPose): its spot, ticks left and reach.
struct ExtractionPortal {
    std::string spot{};
    std::uint32_t ticks_left = 0;
    float reach = 0.0F;

    static constexpr engine_api::NetStateInfo net{.id = "extraction_portals.portal"};
    static void net_fields(auto& self, auto&& field) {
        field("spot", self.spot);
        field("ticks_left", self.ticks_left);
        field("reach", self.reach);
    }
    [[nodiscard]] bool operator==(const ExtractionPortal&) const = default;
};

// On every playing body (shared, given at 0 where the game is decided): its extractions so far and where the last one
// arrived (feet).
struct Extractions {
    std::uint32_t count = 0;
    coresdk_math::Vec3 last_arrival{};

    static constexpr engine_api::NetStateInfo net{.id = "extraction_portals.extractions"};
    static void net_fields(auto& self, auto&& field) {
        field("count", self.count);
        field("last_arrival", self.last_arrival);
    }
    [[nodiscard]] bool operator==(const Extractions&) const = default;
};

}  // namespace retreat::modules_extraction_portals
