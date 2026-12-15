// The number of the current match, on the match entity.
#pragma once

#include <cstdint>

#include "retreat_engine_api/net_state.hpp"

namespace retreat::modules_match {

// Counts the matches, so each start and end has its own sound id.
struct MatchNumber {
    std::uint32_t value = 0;

    static constexpr engine_api::NetStateInfo net{.id = "match.number"};
    static void net_fields(auto& self, auto&& field) {
        field("value", self.value);
    }
    [[nodiscard]] bool operator==(const MatchNumber&) const = default;
};

}  // namespace retreat::modules_match
