#include "retreat_weapon_kit/rules.hpp"

#include <algorithm>

#include "retreat_gameplay_api/time.hpp"

namespace retreat::weapon_kit {

namespace {
// Fills the magazine with what the reserve gives and ends the reload.
void finish_reload(gameplay_api::WeaponStatus& weapon, gameplay_api::AmmoSource& source) {
    weapon.reload_ticks_left = 0;
    weapon.ammo += source.take(weapon.magazine > weapon.ammo ? weapon.magazine - weapon.ammo : 0U);
}
}  // namespace

WeaponTicks WeaponTicks::of(float fire_interval_seconds, float reload_seconds, engine_api::DurationNs timestep_ns) {
    return WeaponTicks{
        .fire_interval = std::max(gameplay_api::ticks_from_seconds(fire_interval_seconds, timestep_ns), 1U),
        .reload = std::max(gameplay_api::ticks_from_seconds(reload_seconds, timestep_ns), 1U)};
}

bool ready_to_send(const gameplay_api::WeaponStatus& weapon, std::uint32_t cooldown, std::uint32_t ticks_until_run,
                   std::optional<std::uint32_t> reserve) {
    const bool loaded = weapon.reload_ticks_left == 0
                            ? weapon.ammo > 0
                            : weapon.reload_ticks_left <= ticks_until_run && (weapon.ammo > 0 || reserve != 0U);
    return cooldown <= ticks_until_run && loaded;
}

bool try_fire(gameplay_api::WeaponStatus& weapon, std::uint32_t& cooldown, WeaponTicks ticks,
              gameplay_api::AmmoSource& source) {
    if (cooldown > late_input_tolerance_ticks || weapon.reload_ticks_left > late_input_tolerance_ticks) {
        return false;
    }
    const bool finishing = weapon.reload_ticks_left > 0;
    if (weapon.ammo == 0 && !(finishing && source.reserve() != 0U)) {
        return false;
    }
    if (finishing) {
        finish_reload(weapon, source);
    }
    --weapon.ammo;
    cooldown += ticks.fire_interval;
    return true;
}

bool try_reload(gameplay_api::WeaponStatus& weapon, WeaponTicks ticks, std::optional<std::uint32_t> reserve) {
    if (weapon.reload_ticks_left > 0 || weapon.ammo >= weapon.magazine || reserve == 0U) {
        return false;
    }
    weapon.reload_ticks_left = ticks.reload;
    return true;
}

void advance_weapon(gameplay_api::WeaponStatus& weapon, std::uint32_t& cooldown, WeaponTicks ticks, bool alive,
                    gameplay_api::AmmoSource& source) {
    cooldown = cooldown > 0 ? cooldown - 1 : 0;
    if (weapon.reload_ticks_left > 0) {
        --weapon.reload_ticks_left;
        if (weapon.reload_ticks_left == 0) {
            finish_reload(weapon, source);
        }
    } else if (weapon.ammo == 0 && alive) {
        try_reload(weapon, ticks, source.reserve());
    }
}

}  // namespace retreat::weapon_kit
