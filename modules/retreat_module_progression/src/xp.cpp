// Experience and levels (port of `XpCurve` and `gain_xp`).
#include "retreat_module_progression/xp.hpp"

#include <algorithm>
#include <limits>

namespace retreat::modules_progression {

std::uint32_t XpCurve::needed(std::uint32_t level) const {
    return first + per_level * (level > 0 ? level - 1 : 0);
}

std::uint32_t gain_xp(gameplay_api::CharacterProgress& progress, std::uint32_t amount, XpCurve curve,
                      std::uint32_t max_level) {
    std::uint32_t gained = 0;
    progress.level = std::clamp(progress.level, 1U, std::max(max_level, 1U));
    if (progress.level < max_level) {
        progress.xp = amount > std::numeric_limits<std::uint32_t>::max() - progress.xp
                          ? std::numeric_limits<std::uint32_t>::max()
                          : progress.xp + amount;
    }
    while (progress.level < max_level && progress.xp >= curve.needed(progress.level)) {
        progress.xp -= curve.needed(progress.level);
        ++progress.level;
        ++gained;
    }
    if (progress.level >= max_level) {
        progress.xp = 0;
    }
    progress.xp_to_next = progress.level >= max_level ? 0 : curve.needed(progress.level);
    return gained;
}

}  // namespace retreat::modules_progression
