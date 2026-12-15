// How monsters look (port of the pure rules of `looks.rs`): their kind's model (or a capsule) animated by animate.hpp;
// a tinted model in its kind's color, red while winding up (an untinted skinned model keeps its own colors: its attack
// clip is the telegraph); drawn from the server's past on clients. Render only.
#pragma once

#include <optional>
#include <string_view>

#include "retreat_engine_api/art_zones.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_module_monsters/animate.hpp"
#include "retreat_module_monsters/model.hpp"

namespace retreat::modules_monsters {

// Scaling plan S2: whether a monster is drawn on this machine. Only where the art of its area is wanted (the engine's
// WantedArtZones; an art zone's id is an area's id, the `areas` module's rule), so a machine that holds a dungeon's
// monsters while its art is freed (a solo game in the city, whose own server keeps the open dungeons) loads no monster
// model. A monster outside every area (`area` empty), or a game without art zones (`wanted` nullptr or every zone), is
// always drawn.
[[nodiscard]] bool monster_drawn_here(const engine_api::WantedArtZones* wanted, std::optional<std::string_view> area);

// The material glow a monster shows for what its animator plays (whole-body clips only). Pure.
[[nodiscard]] engine_api::MaterialGlow monster_glow(const MonsterGlow& glow, const MonsterAnimator& animator,
                                                    const MonsterClips& clips);

}  // namespace retreat::modules_monsters
