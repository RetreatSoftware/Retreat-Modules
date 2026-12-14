// Parties (port of `social.rs`): members cannot hurt each other and see each other on the minimap. The `party` module
// puts PartyMember on every body whose character is in a party (shared, so every machine judges harm the same way).
#pragma once

#include <cstdint>
#include <optional>

#include "retreat_engine_api/net_state.hpp"

namespace retreat::gameplay_api {

// The party a body's character belongs to (shared; absent: in no party).
struct PartyMember {
    std::uint32_t party = 0;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.party_member"};
    static void net_fields(auto& self, auto&& field) {
        field("party", self.party);
    }
    [[nodiscard]] bool operator==(const PartyMember&) const = default;
};

// Whether two bodies' party memberships put them in one party. Pure.
[[nodiscard]] inline bool same_party(const std::optional<PartyMember>& a, const std::optional<PartyMember>& b) {
    return a.has_value() && b.has_value() && a->party == b->party;
}

}  // namespace retreat::gameplay_api
