// When a shot or a reload is allowed (port of `rules.rs`). Pure: the same on the server, a client and in a replay.
// `cooldown` is the weapon module's own state: ticks until the next shot.
#pragma once

#include <cstdint>
#include <optional>

#include "retreat_engine_api/time.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/weapon.hpp"

namespace retreat::weapon_kit {

// The server may run two inputs of a jittery client closer together than the client sent them. A shot this many ticks
// early is accepted, and the missing wait is added to the next one, so the average fire rate cannot exceed the
// configured one.
inline constexpr std::uint32_t late_input_tolerance_ticks = 3;

// A weapon's configured times in fixed ticks (each at least 1).
struct WeaponTicks {
    std::uint32_t fire_interval = 1;
    std::uint32_t reload = 1;

    [[nodiscard]] static WeaponTicks of(float fire_interval_seconds, float reload_seconds,
                                        engine_api::DurationNs timestep_ns);
    [[nodiscard]] bool operator==(const WeaponTicks&) const = default;
};

// Whether this machine should issue a shot now. Asked before the tick's timers run, for a command that runs after
// `ticks_until_run` more of them: 1 for a line queued for the network, 0 for one run at once. `reserve` is empty for
// unlimited ammunition.
[[nodiscard]] bool ready_to_send(const gameplay_api::WeaponStatus& weapon, std::uint32_t cooldown,
                                 std::uint32_t ticks_until_run, std::optional<std::uint32_t> reserve);

// Uses a round if the weapon is ready; false changes nothing.
bool try_fire(gameplay_api::WeaponStatus& weapon, std::uint32_t& cooldown, WeaponTicks ticks,
              gameplay_api::AmmoSource& source);

// Starts a reload unless one runs, the magazine is full or the reserve is empty.
bool try_reload(gameplay_api::WeaponStatus& weapon, WeaponTicks ticks, std::optional<std::uint32_t> reserve);

// One tick of cooldown and reload; an empty magazine starts to reload by itself while `alive`. The rounds leave the
// reserve when the reload is done.
void advance_weapon(gameplay_api::WeaponStatus& weapon, std::uint32_t& cooldown, WeaponTicks ticks, bool alive,
                    gameplay_api::AmmoSource& source);

}  // namespace retreat::weapon_kit
