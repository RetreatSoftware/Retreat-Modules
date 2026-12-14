// The shared parts of `<weapon>.reload` and `assert.<weapon>_*` (port of `commands.rs`).
#pragma once

#include <cstdint>
#include <string_view>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_gameplay_api/weapon.hpp"
#include "retreat_weapon_kit/rules.hpp"

namespace retreat::weapon_kit {

// `<weapon>.reload` (no arguments).
[[nodiscard]] engine_api::CommandResult reload_weapon(engine_api::World& world, const engine_api::CommandArgs& args,
                                                      gameplay_api::WeaponKind kind, WeaponTicks ticks);

// `assert.<weapon>_<what> <player> <expected>`.
[[nodiscard]] engine_api::CommandResult assert_weapon(engine_api::World& world, const engine_api::CommandArgs& args,
                                                      gameplay_api::WeaponKind kind, std::string_view what,
                                                      std::uint32_t (*read)(const gameplay_api::WeaponStatus&));

}  // namespace retreat::weapon_kit
