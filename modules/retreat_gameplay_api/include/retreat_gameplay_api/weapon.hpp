// What a player's weapons show (port of `weapon.rs`): written by the weapon modules, read by the HUD.
#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

#include "retreat_engine_api/net_state.hpp"

namespace retreat::gameplay_api {

// Which weapon. One value per weapon module; the order is the order they are listed in.
enum class WeaponKind : std::uint8_t { Rifle, Launcher };

// Every kind, in listing order (a HUD makes one line for each).
inline constexpr std::array<WeaponKind, 2> all_weapon_kinds = {WeaponKind::Rifle, WeaponKind::Launcher};

// The name a player reads.
[[nodiscard]] constexpr std::string_view weapon_label(WeaponKind kind) {
    return kind == WeaponKind::Rifle ? "Rifle" : "Rockets";
}

// One weapon a player carries.
struct WeaponStatus {
    WeaponKind kind = WeaponKind::Rifle;
    // Shots left in the magazine.
    std::uint32_t ammo = 0;
    std::uint32_t magazine = 0;
    // Ticks until a running reload is done; 0 when not reloading.
    std::uint32_t reload_ticks_left = 0;
    // Shots of this weapon that really hurt someone, as the server counts them. It only grows, so a reader shows a
    // hit marker when it rises.
    std::uint32_t hits_landed = 0;

    static void net_fields(auto& self, auto&& field) {
        field("kind", self.kind);
        field("ammo", self.ammo);
        field("magazine", self.magazine);
        field("reload_ticks_left", self.reload_ticks_left);
        field("hits_landed", self.hits_landed);
    }
    [[nodiscard]] bool operator==(const WeaponStatus&) const = default;
};

// On a player: every weapon it carries, at most one per kind, sorted by kind (so every machine has the same value
// whichever module equipped first). A weapon module changes only its own entry.
class Weapons {
public:
    // nullptr when the weapon is not carried.
    [[nodiscard]] const WeaponStatus* of(WeaponKind kind) const;
    [[nodiscard]] WeaponStatus* of_mut(WeaponKind kind);
    // Adds the weapon, or replaces the one of the same kind.
    void put(const WeaponStatus& status);
    [[nodiscard]] const std::vector<WeaponStatus>& all() const {
        return weapons_;
    }

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.weapons"};
    static void net_fields(auto& self, auto&& field) {
        field("weapons", self.weapons_);
    }
    [[nodiscard]] bool operator==(const Weapons&) const = default;

private:
    std::vector<WeaponStatus> weapons_;
};

}  // namespace retreat::gameplay_api
