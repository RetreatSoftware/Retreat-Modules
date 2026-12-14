#include "retreat_gameplay_api/health.hpp"

#include <algorithm>

namespace retreat::gameplay_api {

Health Health::full(std::uint32_t max) {
    Health health;
    health.max_ = std::max(max, 1U);
    health.current_ = health.max_;
    return health;
}

DamageOutcome Health::apply_damage(std::uint32_t amount) {
    const std::uint32_t applied = std::min(amount, current_);
    current_ -= applied;
    return DamageOutcome{.applied = applied, .killed = applied > 0 && current_ == 0};
}

std::uint32_t Health::heal(std::uint32_t amount) {
    if (!is_alive()) {
        return 0;
    }
    const std::uint32_t healed = std::min(amount, max_ - current_);
    current_ += healed;
    return healed;
}

void Health::set_max(std::uint32_t max) {
    const std::uint32_t next = std::max(max, 1U);
    if (is_alive()) {
        const std::uint32_t missing = max_ - current_;
        current_ = std::max(next > missing ? next - missing : 0U, 1U);
    }
    max_ = next;
}

}  // namespace retreat::gameplay_api
