#include "retreat_module_melee/combo.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <string_view>

#include "retreat_engine_api/number_text.hpp"

namespace retreat::modules_melee {

namespace {

// ticks * percent / 100 rounded to the nearest tick (halves up), in 64 bits so a long tick count cannot overflow.
std::uint32_t percent_of(std::uint32_t ticks, std::uint32_t percent) {
    return static_cast<std::uint32_t>(
        ((static_cast<std::uint64_t>(ticks) * static_cast<std::uint64_t>(percent)) + 50U) / 100U);
}

}  // namespace

std::expected<void, std::string> MeleeCombo::validate() const {
    const std::array<std::pair<std::string_view, std::uint32_t>, 3> step_counts{
        {{"combo.bare_hands_steps", bare_hands_steps},
         {"combo.one_handed_steps", one_handed_steps},
         {"combo.two_handed_steps", two_handed_steps}}};
    for (const auto& [field, steps] : step_counts) {
        if (steps == 0) {
            return std::unexpected(std::format("{} must be 1 or more (1: no combo)", field));
        }
    }
    if (final_recover_percent < 100) {
        return std::unexpected(
            std::format("combo.final_recover_percent must be 100 or more, got {}", final_recover_percent));
    }
    if (!(std::isfinite(window_seconds) && window_seconds >= 0.0F)) {
        return std::unexpected(
            std::format("combo.window_seconds must be 0 or more, got {}", engine_api::display_number(window_seconds)));
    }
    return {};
}

StepTiming step_timing(const MeleeCombo& combo, std::uint32_t steps, std::uint32_t index, std::uint32_t opening_windup,
                       std::uint32_t attack_ticks, std::uint32_t window_ticks) {
    const std::uint32_t windup = index == 0 ? opening_windup : percent_of(opening_windup, combo.chained_windup_percent);
    const std::uint32_t after_opening = attack_ticks > opening_windup ? attack_ticks - opening_windup : 0;
    const std::uint32_t short_recovery = std::max(after_opening, 1U);
    const std::uint32_t long_recovery =
        std::max(percent_of(short_recovery, combo.final_recover_percent), short_recovery);
    const bool last = index + 1 >= steps;
    const std::uint32_t damage_percent = last && steps > 1 ? combo.finisher_damage_percent : 100U;
    if (last) {
        const std::uint32_t ends_at = windup + long_recovery;
        return StepTiming{.windup = windup,
                          .chain_at = ends_at,
                          .window_end = ends_at,
                          .ends_at = ends_at,
                          .damage_percent = damage_percent};
    }
    const std::uint32_t chain_at = windup + short_recovery;
    const std::uint32_t window_end = chain_at + window_ticks;
    // The window must close before the step ends, or a late press would start a new combo with the opening wind-up
    // instead of chaining.
    return StepTiming{.windup = windup,
                      .chain_at = chain_at,
                      .window_end = window_end,
                      .ends_at = std::max(windup + long_recovery, window_end + 1),
                      .damage_percent = damage_percent};
}

ComboProgress ComboProgress::starting(std::uint32_t step, std::uint32_t steps, const StepTiming& timing) {
    return ComboProgress{.step = step,
                         .steps = steps,
                         .elapsed = 0,
                         .chain_at = timing.chain_at,
                         .window_end = timing.window_end,
                         .ends_at = timing.ends_at};
}

std::optional<ComboProgress> ComboProgress::advanced(std::uint32_t ticks) const {
    // Saturating add: a huge `ticks` ends the step.
    const std::uint32_t elapsed_now = elapsed > std::numeric_limits<std::uint32_t>::max() - ticks
                                          ? std::numeric_limits<std::uint32_t>::max()
                                          : elapsed + ticks;
    if (elapsed_now >= ends_at) {
        return std::nullopt;
    }
    ComboProgress next = *this;
    next.elapsed = elapsed_now;
    return next;
}

std::optional<std::uint32_t> next_step(const std::optional<ComboProgress>& progress) {
    if (!progress.has_value()) {
        return 0U;
    }
    if (!progress->is_last() && progress->elapsed >= progress->chain_at && progress->elapsed <= progress->window_end) {
        return progress->step + 1;
    }
    return std::nullopt;
}

}  // namespace retreat::modules_melee
