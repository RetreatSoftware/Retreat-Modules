// Replaces the tests of `gate.rs`.
#include "retreat_gameplay_api/gate.hpp"

#include <gtest/gtest.h>

#include <string>

namespace retreat::gameplay_api {
namespace {

TEST(GateRanks, GoFromEToSAndParseTheirLetters) {
    std::string letters;
    for (const GateRank rank : all_gate_ranks) {
        letters += gate_rank_letter(rank);
    }
    EXPECT_EQ(letters, "EDCBAS");
    for (std::size_t index = 0; index < all_gate_ranks.size(); ++index) {
        const GateRank rank = all_gate_ranks[index];
        EXPECT_EQ(gate_rank_index(rank), index);
        EXPECT_EQ(parse_gate_rank(gate_rank_letter(rank)), rank);
    }
    EXPECT_EQ(parse_gate_rank("c"), GateRank::C);
    EXPECT_EQ(parse_gate_rank("X"), std::nullopt);
}

TEST(GateRanks, OnlyEHasNoWeakerRank) {
    EXPECT_EQ(weaker_gate_rank(GateRank::E), std::nullopt);
    EXPECT_EQ(weaker_gate_rank(GateRank::D), GateRank::E);
    EXPECT_EQ(weaker_gate_rank(GateRank::S), GateRank::A);
}

}  // namespace
}  // namespace retreat::gameplay_api
