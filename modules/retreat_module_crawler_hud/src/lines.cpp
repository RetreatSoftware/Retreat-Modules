#include "retreat_module_crawler_hud/lines.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace retreat::modules_crawler_hud {

float bar_fill(std::uint32_t current, std::uint32_t max) {
    if (max == 0) {
        return 0.0F;
    }
    return std::clamp(static_cast<float>(current) / static_cast<float>(max), 0.0F, 1.0F);
}

std::string ability_line(std::span<const std::string> known, const gameplay_api::AbilityCooldowns& cooldowns,
                         const gameplay_api::AbilityCatalog& catalog, float tick_seconds,
                         std::span<const std::string> keys) {
    std::string line;
    const std::size_t count = std::min(known.size(), keys.size());
    for (std::size_t index = 0; index < count; ++index) {
        const std::string& id = known[index];
        const gameplay_api::AbilityDef* ability = catalog.ability(id);
        const std::string& name = ability != nullptr ? ability->name : id;
        const std::uint32_t ticks = cooldowns.cooldown(id);
        if (!line.empty()) {
            line += "   ";
        }
        if (ticks == 0) {
            line += std::format("{} {} ready", keys[index], name);
        } else {
            const auto seconds = static_cast<std::uint32_t>(std::ceil(static_cast<float>(ticks) * tick_seconds));
            line += std::format("{} {} {} s", keys[index], name, seconds);
        }
    }
    return line;
}

std::string protection_line(std::uint32_t ticks, float tick_seconds) {
    return std::format("Protected {} s",
                       static_cast<std::uint32_t>(std::ceil(static_cast<float>(ticks) * tick_seconds)));
}

std::string channel_line(const gameplay_api::Channel& channel) {
    return std::format("{} {}%", gameplay_api::channel_action_label(channel.action),
                       static_cast<std::uint32_t>(std::floor(channel.fraction() * 100.0F)));
}

bool channel_notice_visible(float shown_seconds) {
    return shown_seconds < channel_notice_seconds;
}

}  // namespace retreat::modules_crawler_hud
