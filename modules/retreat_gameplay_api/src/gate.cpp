#include "retreat_gameplay_api/gate.hpp"

namespace retreat::gameplay_api {

std::string_view gate_rank_letter(GateRank rank) {
    switch (rank) {
        case GateRank::E:
            return "E";
        case GateRank::D:
            return "D";
        case GateRank::C:
            return "C";
        case GateRank::B:
            return "B";
        case GateRank::A:
            return "A";
        case GateRank::S:
            break;
    }
    return "S";
}

std::optional<GateRank> parse_gate_rank(std::string_view text) {
    if (text.size() != 1) {
        return std::nullopt;
    }
    // ASCII only, as Rust's eq_ignore_ascii_case.
    const char letter = (text[0] >= 'a' && text[0] <= 'z') ? static_cast<char>(text[0] - 'a' + 'A') : text[0];
    for (const GateRank rank : all_gate_ranks) {
        if (gate_rank_letter(rank)[0] == letter) {
            return rank;
        }
    }
    return std::nullopt;
}

std::optional<GateRank> weaker_gate_rank(GateRank rank) {
    const std::size_t index = gate_rank_index(rank);
    if (index == 0) {
        return std::nullopt;
    }
    return all_gate_ranks[index - 1];
}

}  // namespace retreat::gameplay_api
