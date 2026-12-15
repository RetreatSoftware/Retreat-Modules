// The HUD's text and fills, pure (port of the pure functions of lib.rs).
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "retreat_gameplay_api/interaction.hpp"
#include "retreat_gameplay_api/progression.hpp"

namespace retreat::modules_crawler_hud {

// How long a ChannelNotice shows after it changes (placeholder).
inline constexpr float channel_notice_seconds = 3.0F;

// How full a bar of `current` out of `max` is (0 when `max` is 0).
[[nodiscard]] float bar_fill(std::uint32_t current, std::uint32_t max);

// "1 Cleave ready   2 War cry 12 s": each known ability (at most one per key of `keys`) with its key and cooldown,
// seconds rounded up. Empty without abilities.
[[nodiscard]] std::string ability_line(std::span<const std::string> known,
                                       const gameplay_api::AbilityCooldowns& cooldowns,
                                       const gameplay_api::AbilityCatalog& catalog, float tick_seconds,
                                       std::span<const std::string> keys);

// "Protected 3 s" for `ticks` left (seconds rounded up).
[[nodiscard]] std::string protection_line(std::uint32_t ticks, float tick_seconds);

// "Extracting 62%" for a channel: its label and how full it is.
[[nodiscard]] std::string channel_line(const gameplay_api::Channel& channel);

// Whether a notice that has shown `shown_seconds` so far still shows.
[[nodiscard]] bool channel_notice_visible(float shown_seconds);

}  // namespace retreat::modules_crawler_hud
