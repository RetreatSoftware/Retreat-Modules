#include "retreat_gameplay_api/combat.hpp"

#include <algorithm>
#include <cmath>

#include "retreat_coresdk_math/scalar.hpp"
#include "retreat_coresdk_math/trig.hpp"
#include "retreat_gameplay_api/look.hpp"

namespace retreat::gameplay_api {

bool can_harm(std::optional<CombatFaction> attacker, CombatFaction target, const AreaRules* rules, bool same_party) {
    if (rules != nullptr && rules->safe) {
        return false;
    }
    // Party members never hurt each other.
    if (same_party) {
        return false;
    }
    if (attacker == CombatFaction::player() && target == CombatFaction::player()) {
        return rules == nullptr || rules->pvp;
    }
    return !(attacker == CombatFaction::monster() && target == CombatFaction::monster());
}

bool guard_blocks(const Guard& guard, Vec3 position, float yaw, Vec3 from) {
    if (!guard.raised) {
        return false;
    }
    const Vec3 forward = horizontal_axes(yaw).forward;
    Vec3 toward = from - position;
    toward.y = 0.0F;
    // glam's try_normalize: the reciprocal of the length must be finite and positive.
    const float reciprocal = 1.0F / coresdk_math::length(toward);
    if (!(std::isfinite(reciprocal) && reciprocal > 0.0F)) {
        return true;
    }
    // Rust's to_radians: one multiplication by pi / 180.
    const float half = (coresdk_math::clamp(guard.arc_degrees, 0.0F, 360.0F) / 2.0F) * (coresdk_math::pi / 180.0F);
    return coresdk_math::dot(toward * reciprocal, forward) >= coresdk_math::cosine(half);
}

Vitals Vitals::full(std::uint32_t stamina_points, std::uint32_t mana_points) {
    return Vitals{.stamina_milli = stamina_points * milli,
                  .stamina_max = stamina_points,
                  .mana_milli = mana_points * milli,
                  .mana_max = mana_points,
                  .stamina_rest_ticks = 0};
}

bool Vitals::try_spend_stamina(std::uint32_t amount_milli, std::uint32_t rest_ticks) {
    if (amount_milli == 0) {
        return true;
    }
    if (stamina_milli < amount_milli) {
        return false;
    }
    stamina_milli -= amount_milli;
    stamina_rest_ticks = std::max(stamina_rest_ticks, rest_ticks);
    return true;
}

bool Vitals::drain_stamina(std::uint32_t amount_milli, std::uint32_t rest_ticks) {
    if (stamina_milli == 0) {
        return false;
    }
    stamina_milli -= std::min(stamina_milli, amount_milli);
    stamina_rest_ticks = std::max(stamina_rest_ticks, rest_ticks);
    return true;
}

bool Vitals::try_spend_mana(std::uint32_t amount_milli) {
    if (mana_milli < amount_milli) {
        return false;
    }
    mana_milli -= amount_milli;
    return true;
}

void Vitals::set_maximums(std::uint32_t new_stamina_max, std::uint32_t new_mana_max) {
    const auto grow = [](std::uint32_t current, std::uint32_t old_max, std::uint32_t new_max) {
        const std::uint32_t old_top = old_max * milli;
        const std::uint32_t new_top = new_max * milli;
        const std::uint32_t missing = old_top - std::min(old_top, current);
        return new_top - std::min(new_top, missing);
    };
    stamina_milli = grow(stamina_milli, stamina_max, new_stamina_max);
    mana_milli = grow(mana_milli, mana_max, new_mana_max);
    stamina_max = new_stamina_max;
    mana_max = new_mana_max;
}

}  // namespace retreat::gameplay_api
