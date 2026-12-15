// What every machine draws of a special (port of the drawing part of `special.rs`): the telegraph on every spot from
// its start to that spot's hit, and what follows the hits (boulders, dust, crystals, a box's flash, a shockwave's
// ring). Pure rules; the system that spawns and updates the parts is show_marks.cpp. Render only.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_module_monsters/animate.hpp"
#include "retreat_module_monsters/config.hpp"
#include "retreat_module_monsters/monster.hpp"
#include "retreat_module_monsters/state.hpp"

namespace retreat::modules_monsters {

// What one telegraph part draws (Rust `PartVisual`): its kind says which visual member holds it and which marker the
// part carries (`assert.monster_marks` and the other counts).
struct PartVisual {
    enum class Kind : std::uint8_t {
        // A spot's circle (DiscVisual, counted by MonsterMarkCircle).
        Circle,
        // A circle's rim (DiscVisual).
        Rim,
        // A crack piece (BoxVisual).
        Crack,
        // A boulder's main block (BoxVisual, counted by MonsterRock).
        Rock,
        // A boulder's fused block or a piece of debris (BoxVisual, not counted).
        Chip,
        // The impact dust (DiscVisual, counted by MonsterDust).
        Dust,
        // A box area's fill (GroundRectVisual, counted like a circle: the area of its one spot).
        Area,
        // A box area's rim strip, growing fill or flash (GroundRectVisual, not counted).
        Strip,
        // A rising crystal (CrystalVisual, counted by MonsterCrystal).
        Crystal,
        // A shockwave's travelling ring (DiscVisual, counted by MonsterShockwaveRing).
        Ring,
    };
    Kind kind = Kind::Circle;
    engine_api::DiscVisual disc{};
    engine_api::BoxVisual box{};
    engine_api::GroundRectVisual rect{};
    engine_api::CrystalVisual crystal{};

    [[nodiscard]] static PartVisual of_disc(Kind kind, engine_api::DiscVisual disc);
    [[nodiscard]] static PartVisual of_box(Kind kind, engine_api::BoxVisual box);
    [[nodiscard]] static PartVisual of_rect(Kind kind, engine_api::GroundRectVisual rect);
    [[nodiscard]] static PartVisual of_crystal(engine_api::CrystalVisual crystal);
};

// One telegraph part to draw: its name's last part (`mark_<spot>_<what>`), where, and what.
struct MarkPart {
    std::string name;
    engine_api::Transform transform{};
    PartVisual visual{};
};

// The parts of one monster's mark telegraph this machine draws (local, render only): their names in mark_parts' order
// (a changed list is spawned again), the spots they were drawn on (in hit order) and the monster's feet, kept to draw
// what follows a hit after the shared marks go.
struct MarkParts {
    std::vector<std::string> names{};
    std::vector<Vec3> spots{};
    Vec3 feet{};
    // Which special and which use of it (Monster::special, the special count at its start).
    std::pair<std::uint32_t, std::uint32_t> special{};
    // Seconds since that special began on this machine: the animator's special clock while it runs, then counted on by
    // frame time (the effects may outlast the clips).
    float seconds = 0.0F;
    // Whether an animator's clock ever timed it. Without one (no model: tests, placeholders) nothing is drawn after the
    // shared marks go, since nothing says how far the effects are.
    bool clocked = false;
};

// Seconds since the special began on this machine, from the animator (empty without one or once its special's clips
// are over).
[[nodiscard]] std::optional<float> special_seconds(const MonsterAnimator* animator);

// The circle, rim and cracks of a round area of `radius` at `spot` (`progress` 0 at the start, 1 at its hit), named
// `mark_<index>_*`. Pure.
[[nodiscard]] std::vector<MarkPart> circle_parts(const MonsterMarkTelegraph& telegraph, std::size_t index, Vec3 spot,
                                                 float radius, float progress);

// The fill, rim strips and growing fill of a box area of `length` x `width` on `spot`, its length along `yaw`
// (`progress` 0 at the start, 1 at the hit; after the hit only the fading flash, `flash` 1 at the hit to 0), named
// `mark_0_*`. Pure.
[[nodiscard]] std::vector<MarkPart> box_parts(const MonsterMarkTelegraph& telegraph, Vec3 spot, float yaw, float length,
                                              float width, float progress, std::optional<float> flash);

// Every part of a special's telegraph and what follows its hits at `seconds` after its start: `spots` in hit order
// (spots_in_order), `feet` the monster's. Circles: before each spot's own hit its circle, rim and cracks; with a
// rockfall its boulders, dust and debris; with crystals the prisms rising at its hit. A box: its fill, rim strips and a
// fill growing from the monster's side until the hit, then a short fading flash. A shockwave: the circle it will reach
// until the hit, then its ring travelling out. Pure.
[[nodiscard]] std::vector<MarkPart> mark_parts(const MonsterSpecial& special, Vec3 feet, const std::vector<Vec3>& spots,
                                               float seconds);

// The special a monster shows now on this machine and where (empty: none), from its shared `marks` while they last,
// else from what this machine `kept` until everything after the last hit is drawn. `clock` is the animator's special
// clock (special_seconds). The result's names are empty: the caller fills them. Pure.
[[nodiscard]] std::optional<MarkParts> shown_special(const MarkParts* kept, const Monster& monster,
                                                     const MonsterSpecial& special, const MonsterMark* marks, Vec3 feet,
                                                     std::optional<float> clock, float frame_seconds);

}  // namespace retreat::modules_monsters
