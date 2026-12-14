// Crawler projectiles (port of `projectile.rs`): arrows, staff bolts, spell bolts and a monster's spit. Three modules
// shoot them (`ranged`, `abilities`, `monsters`); each flies only its own (ProjectileSource) with the combat kit's
// shared flight, so the rules are the same.
//
// A projectile is a bodyless entity made with the engine's spawn_predicted (the shooter's client shows it at once) with
// a Projectile and a NetPose. It flies straight, meets bodies as they are now (not rewound), hits what it meets first
// and stays a few ticks after its end so every client hears of it.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::gameplay_api {

// The module that flies a projectile.
enum class ProjectileSource : std::uint8_t {
    Ranged,
    Ability,
    // A ranged monster's attack (`monsters`: the cave spider's Venom Spit).
    Monster
};

// How a projectile is drawn.
enum class ProjectileLook : std::uint8_t {
    Arrow,
    Bolt,
    // A monster's thrown glob (its own colour and size come from the monster's data).
    Spit
};

// A projectile in flight (shared).
struct Projectile {
    ProjectileSource source = ProjectileSource::Ranged;
    ProjectileLook look = ProjectileLook::Arrow;
    // The entity name of who shot it (never hit by its own shot).
    std::string shooter{};
    // The shooter's player, if a player shot it (whose machine draws it in the present).
    std::optional<PlayerId> player{};
    // Metres per second, along the flight.
    Vec3 velocity{};
    float radius = 0.0F;
    // Hit points on a hit, already scaled by the shooter's power.
    std::uint32_t damage = 0;
    HitKind kind = HitKind::Melee;
    // Metres it may still fly.
    float range_left = 0.0F;
    // Ticks since it hit or ran out (0 while flying).
    std::uint32_t ended = 0;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.projectile"};
    static void net_fields(auto& self, auto&& field) {
        field("source", self.source);
        field("look", self.look);
        field("shooter", self.shooter);
        field("player", self.player);
        field("velocity", self.velocity);
        field("radius", self.radius);
        field("damage", self.damage);
        field("kind", self.kind);
        field("range_left", self.range_left);
        field("ended", self.ended);
    }
    [[nodiscard]] bool operator==(const Projectile&) const = default;
};

}  // namespace retreat::gameplay_api
