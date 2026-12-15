// Experience and levels, pure (port of `XpCurve` and `gain_xp`).
#pragma once

#include <cstdint>

#include "retreat_gameplay_api/progression.hpp"

namespace retreat::modules_progression {

// Experience a level needs: `first` for level 1 to 2, `per_level` more for each level after.
struct XpCurve {
    std::uint32_t first = 0;
    std::uint32_t per_level = 0;

    // Experience from `level` to the next.
    [[nodiscard]] std::uint32_t needed(std::uint32_t level) const;
    [[nodiscard]] bool operator==(const XpCurve&) const = default;
};

// Adds `amount` experience: levels rise while the experience reaches the need, up to `max_level` (where experience
// stops counting). Returns how many levels were gained.
[[nodiscard]] std::uint32_t gain_xp(gameplay_api::CharacterProgress& progress, std::uint32_t amount, XpCurve curve,
                                    std::uint32_t max_level);

}  // namespace retreat::modules_progression
