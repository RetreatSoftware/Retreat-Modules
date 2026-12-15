// The render-only systems of the Update schedule, in the order `install_monster_looks` chains them (install_looks.cpp).
// Each runs on every machine, derives what is drawn from shared state and never changes the simulation.
#pragma once

#include "retreat_engine_api/world.hpp"

namespace retreat::modules_monsters {

// Steps every modelled monster's MonsterAnimator once a frame (animate_system.cpp).
void animate_monsters(engine_api::World& world);
// Model or capsule, colour and drawing between ticks (looks.cpp).
void dress_monsters(engine_api::World& world);
// A HitFlash when a monster's health dropped (looks.cpp).
void flash_hit_monsters(engine_api::World& world);
// The MaterialGlow of a model's glowing materials (looks.cpp).
void glow_monsters(engine_api::World& world);
// The sphere of a monster's projectile (projectile_looks.cpp).
void dress_monster_projectiles(engine_api::World& world);
// The ground telegraph of a winding-up area kind (telegraphs.cpp).
void show_telegraphs(engine_api::World& world);
// The fragments of an area kind's burst (telegraphs.cpp).
void throw_fragments(engine_api::World& world);
// The telegraph of a special and what follows its hits (show_marks.cpp).
void show_marks(engine_api::World& world);

// Seconds of this frame on the virtual clock (under a command script one fixed tick).
[[nodiscard]] float frame_seconds(engine_api::World& world);

}  // namespace retreat::modules_monsters
