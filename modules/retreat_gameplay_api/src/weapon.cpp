#include "retreat_gameplay_api/weapon.hpp"

#include <algorithm>

namespace retreat::gameplay_api {

const WeaponStatus* Weapons::of(WeaponKind kind) const {
    const auto found = std::ranges::find(weapons_, kind, &WeaponStatus::kind);
    return found == weapons_.end() ? nullptr : &*found;
}

WeaponStatus* Weapons::of_mut(WeaponKind kind) {
    const auto found = std::ranges::find(weapons_, kind, &WeaponStatus::kind);
    return found == weapons_.end() ? nullptr : &*found;
}

void Weapons::put(const WeaponStatus& status) {
    if (WeaponStatus* found = of_mut(status.kind)) {
        *found = status;
        return;
    }
    weapons_.push_back(status);
    std::ranges::sort(weapons_, {}, &WeaponStatus::kind);  // one entry per kind: a total order
}

}  // namespace retreat::gameplay_api
