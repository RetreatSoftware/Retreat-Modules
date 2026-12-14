// Replaces the channel tests of crates/retreat_gameplay_api/tests/gameplay_api/main.rs.
#include "retreat_gameplay_api/interaction.hpp"

#include <gtest/gtest.h>

namespace retreat::gameplay_api {
namespace {

TEST(Channels, FillFromZeroToOneAndNeverBelowOneTick) {
    Channel channel = Channel::start(ChannelAction::Extract, 4, Vec3{1.0F, 0.0F, 2.0F});
    EXPECT_EQ(channel.fraction(), 0.0F);
    channel.ticks_left = 1;
    EXPECT_EQ(channel.fraction(), 0.75F);
    channel.ticks_left = 0;
    EXPECT_EQ(channel.fraction(), 1.0F);
    EXPECT_EQ(Channel::start(ChannelAction::Extract, 0, Vec3{}).total_ticks, 1U);
}

TEST(Channels, AreInterruptedByDeathAHitAnAttackOrMovingInThatOrder) {
    const Vec2 start{1.0F, 2.0F};
    const Vec3 here{1.1F, 0.0F, 2.0F};
    const Vec3 far_away{2.0F, 0.0F, 2.0F};
    const auto check = [start](Vec3 feet, bool alive, bool hurt, bool attacked) {
        return channel_interruption(start, feet, 0.3F, alive, hurt, attacked);
    };
    EXPECT_EQ(check(here, true, false, false), std::nullopt);
    EXPECT_EQ(check(far_away, true, false, false), ChannelInterruption::Moved);
    EXPECT_EQ(check(here, true, false, true), ChannelInterruption::Attacked);
    EXPECT_EQ(check(far_away, true, true, true), ChannelInterruption::Hurt);
    EXPECT_EQ(check(far_away, false, true, true), ChannelInterruption::Died);
}

TEST(Channels, TheSameNoticeTwiceHasTwoSerials) {
    const ChannelNotice first = next_channel_notice(nullptr, "Cancelled: you moved");
    const ChannelNotice second = next_channel_notice(&first, "Cancelled: you moved");
    EXPECT_EQ(first.serial, 1U);
    EXPECT_EQ(second.serial, 2U);
}

}  // namespace
}  // namespace retreat::gameplay_api
