#include "retreat_gameplay_api/interaction.hpp"

#include <algorithm>
#include <cmath>

#include "retreat_coresdk_math/scalar.hpp"

namespace retreat::gameplay_api {

std::string_view channel_action_label(ChannelAction action) {
    switch (action) {
        case ChannelAction::EnterDungeon:
            return "Entering the dungeon";
        case ChannelAction::LeaveEntrance:
            return "Leaving the dungeon";
        case ChannelAction::Extract:
            return "Extracting";
        case ChannelAction::OpenLoot:
            return "Looting";
        case ChannelAction::OpenDoor:
            break;
    }
    return "Opening the wall";
}

Channel Channel::start(ChannelAction action, std::uint32_t total_ticks, Vec3 feet) {
    const std::uint32_t total = std::max(total_ticks, 1U);
    return Channel{.action = action, .ticks_left = total, .total_ticks = total, .start_x = feet.x, .start_z = feet.z};
}

float Channel::fraction() const {
    const std::uint32_t done = total_ticks - std::min(total_ticks, ticks_left);
    return coresdk_math::clamp(static_cast<float>(done) / static_cast<float>(std::max(total_ticks, 1U)), 0.0F, 1.0F);
}

ChannelNotice next_channel_notice(const ChannelNotice* notice, std::string_view text) {
    return ChannelNotice{.text = std::string(text), .serial = (notice != nullptr ? notice->serial : 0U) + 1U};
}

std::string_view channel_interruption_notice(ChannelInterruption reason) {
    switch (reason) {
        case ChannelInterruption::Moved:
            return "Cancelled: you moved";
        case ChannelInterruption::Hurt:
            return "Cancelled: you were hit";
        case ChannelInterruption::Attacked:
            return "Cancelled: you attacked";
        case ChannelInterruption::Died:
            break;
    }
    return "Cancelled";
}

std::optional<ChannelInterruption> channel_interruption(Vec2 start_xz, Vec3 feet, float tolerance, bool alive,
                                                        bool hurt, bool attacked) {
    if (!alive) {
        return ChannelInterruption::Died;
    }
    if (hurt) {
        return ChannelInterruption::Hurt;
    }
    if (attacked) {
        return ChannelInterruption::Attacked;
    }
    const float x = start_xz.x - feet.x;
    const float z = start_xz.y - feet.z;
    if (std::sqrt((x * x) + (z * z)) > tolerance) {
        return ChannelInterruption::Moved;
    }
    return std::nullopt;
}

}  // namespace retreat::gameplay_api
