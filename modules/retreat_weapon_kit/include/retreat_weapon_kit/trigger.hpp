// This machine's fire and reload buttons and aim (port of `trigger.rs`). The camera looks over a shoulder and the shot
// leaves the eyes, so the eyes are aimed at what the center of the screen shows.
#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/weapon.hpp"

namespace retreat::weapon_kit {

// What a weapon module asks with, once per tick. The action ids point at string literals.
struct Trigger {
    gameplay_api::WeaponKind kind = gameplay_api::WeaponKind::Rifle;
    // Action id of the fire button (held: automatic fire).
    std::string_view fire_action;
    // Action id of the reload button (acts on the press).
    std::string_view reload_action;
    // How far the weapon aims, metres.
    float range = 0.0F;
};

// What to send now: a reload, or a shot with its aim.
struct TriggerOrder {
    enum class Kind : std::uint8_t { Reload, Fire };

    Kind kind = Kind::Reload;
    gameplay_api::LookAngles aim;
    // The server tick the others are drawn at, or 0 for "now".
    double view_tick = 0.0;
};

// What the trigger remembers from the tick before (a resource of the module; not rolled back).
class TriggerMemory {
public:
    // Whether the held fire button counts: not while it is the press that asked for the cursor (a click into the game
    // takes the mouse, it does not shoot). Pure.
    bool fires(bool fire_held, bool cursor_wanted);
    // True on the tick the reload button goes down.
    bool reload_pressed(bool reload_held);

private:
    bool reload_was_down_ = false;
    bool cursor_was_wanted_ = false;
    // The fire button is down from the click that took the cursor.
    bool swallowed_ = false;
};

// The local character's weapon cooldown, empty before it has the weapon.
using CooldownReader = std::optional<std::uint32_t> (*)(engine_api::World&, engine_api::Entity);

// Call it from FixedUpdate, never during a replay: this tick's buttons are not a replay's.
[[nodiscard]] std::optional<TriggerOrder> pull_trigger(engine_api::World& world, const Trigger& trigger,
                                                       CooldownReader cooldown, TriggerMemory& memory);

// The view angles from `eye` towards `target`; empty when they are the same point.
[[nodiscard]] std::optional<gameplay_api::LookAngles> aim_angles(gameplay_api::Vec3 eye, gameplay_api::Vec3 target);

}  // namespace retreat::weapon_kit
