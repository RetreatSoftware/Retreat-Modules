// Replaces the Rust test of `ticks_from_seconds` in crates/retreat_gameplay_api/tests/gameplay_api/main.rs.
#include "retreat_gameplay_api/time.hpp"

#include <gtest/gtest.h>

#include <limits>

namespace retreat::gameplay_api {
namespace {

constexpr engine_api::DurationNs tick = engine_api::default_fixed_timestep_ns;

TEST(TicksFromSeconds, RoundsUpToWholeTicks) {
    EXPECT_EQ(ticks_from_seconds(3.0F, tick), 192U);
    EXPECT_EQ(ticks_from_seconds(0.15F, tick), 10U);
    EXPECT_EQ(ticks_from_seconds(0.001F, tick), 1U);
}

TEST(TicksFromSeconds, IsZeroForNothingAndSaturates) {
    EXPECT_EQ(ticks_from_seconds(0.0F, tick), 0U);
    EXPECT_EQ(ticks_from_seconds(-1.0F, tick), 0U);
    EXPECT_EQ(ticks_from_seconds(std::numeric_limits<float>::quiet_NaN(), tick), 0U);
    EXPECT_EQ(ticks_from_seconds(std::numeric_limits<float>::infinity(), tick),
              std::numeric_limits<std::uint32_t>::max());
}

}  // namespace
}  // namespace retreat::gameplay_api
