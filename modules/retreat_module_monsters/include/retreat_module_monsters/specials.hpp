// A kind's specials: attacks on marked spots, their telegraphs and shapes (game data; port of the special types of
// `lib.rs`). A Rust enum with data is a struct with a Kind and factory functions.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "retreat_module_monsters/attacks.hpp"

namespace retreat::modules_monsters {

// Crystals bursting out of the ground on a spot at its hit (render only, from the special's own clock): `count` glowing
// prisms rise from below the floor to `height` metres within `rise_seconds`, stand `rest_seconds`, then go.
struct MonsterCrystals {
    std::uint32_t count = 0;
    float height = 0.0F;
    // Metres across the middle prism (the others are smaller).
    float width = 0.0F;
    float rise_seconds = 0.0F;
    float rest_seconds = 0.0F;
    Color3 color{};
    float glow = 0.0F;

    // Seconds after a spot's hit until its crystals are gone.
    [[nodiscard]] float after_hit_seconds() const {
        return rise_seconds + rest_seconds;
    }
    [[nodiscard]] bool operator==(const MonsterCrystals&) const = default;
};

// Boulders falling onto every spot of a special (render only): from `from_seconds` after the start `rocks` boulders per
// spot drop from `height` metres above it and land at the hit; a dust burst and debris follow for `dust_seconds`; the
// boulders lie `rest_seconds`, then everything goes.
struct MonsterRockfall {
    float from_seconds = 0.0F;
    float height = 0.0F;
    std::uint32_t rocks = 0;
    float size = 0.0F;
    Color3 color{};
    float rest_seconds = 0.0F;
    float dust_seconds = 0.0F;
    Color3 dust_color{};
    float dust_opacity = 0.0F;

    // Seconds after the hit until nothing of the rockfall is drawn any more.
    [[nodiscard]] float after_hit_seconds() const {
        return rest_seconds > dust_seconds ? rest_seconds : dust_seconds;
    }
    [[nodiscard]] bool operator==(const MonsterRockfall&) const = default;
};

// How the marked spot of a special looks on every client while it comes (render only): a circle of the hit's radius,
// its rim, and cracks running out from the middle that grow to the rim as the hit nears.
struct MonsterMarkTelegraph {
    Color3 color{};
    float opacity = 0.0F;
    // Metres: the rim's width inside the radius.
    float rim = 0.0F;
    // How many cracks run out from the middle (0: none).
    std::uint32_t cracks = 0;
    Color3 crack_color{};
    float crack_glow = 0.0F;
    // Metres: a crack's width.
    float crack_width = 0.0F;
    std::optional<MonsterRockfall> rockfall{};
    std::optional<MonsterCrystals> crystals{};

    [[nodiscard]] bool operator==(const MonsterMarkTelegraph&) const = default;
};

// Where a special's spots lie, locked at its start.
struct MonsterSpecialAim {
    enum class Kind : std::uint8_t {
        // The target's feet (with MonsterSpecial::spots also the nearest other players' feet in range).
        Feet,
        // One spot `distance` metres ahead of the monster's feet, towards its target.
        Ahead,
        // The monster's own feet: a shockwave round it.
        Itself,
    };
    Kind kind = Kind::Feet;
    float distance = 0.0F;

    [[nodiscard]] static MonsterSpecialAim feet() {
        return {.kind = Kind::Feet, .distance = 0.0F};
    }
    [[nodiscard]] static MonsterSpecialAim ahead(float metres) {
        return {.kind = Kind::Ahead, .distance = metres};
    }
    [[nodiscard]] static MonsterSpecialAim itself() {
        return {.kind = Kind::Itself, .distance = 0.0F};
    }
    [[nodiscard]] std::string debug() const;
    [[nodiscard]] bool operator==(const MonsterSpecialAim&) const = default;
};

// A ring that grows out of a special's spot from its hit: its front moves `speed` metres a second; whoever its band
// (`width` metres behind the front) passes over is hurt once unless a wall stands between or their feet are more than
// `clear_height` above the spot's ground then. It goes when its front reaches the special's radius.
struct MonsterShockwave {
    float speed = 0.0F;
    float width = 0.0F;
    float clear_height = 0.0F;
    Color3 color{};
    float opacity = 0.0F;

    // Seconds the front takes from the spot to `radius`.
    [[nodiscard]] float travel_seconds(float radius) const {
        return radius / speed;
    }
    [[nodiscard]] bool operator==(const MonsterShockwave&) const = default;
};

// What a special's hit covers. Every shape hurts a combatant at most once per special and never through a wall.
struct MonsterSpecialArea {
    enum class Kind : std::uint8_t {
        // A circle of MonsterSpecial::radius round every spot.
        Circles,
        // A rectangle centred on the one spot, `length` metres along the line from the monster's feet through the spot
        // and `width` across; the special's radius is unused.
        Box,
        // A ring growing from the spot from the hit out to MonsterSpecial::radius.
        Shockwave,
    };
    Kind kind = Kind::Circles;
    float length = 0.0F;
    float width = 0.0F;
    MonsterShockwave wave{};

    [[nodiscard]] static MonsterSpecialArea circles() {
        return {};
    }
    [[nodiscard]] static MonsterSpecialArea box(float box_length, float box_width) {
        return {.kind = Kind::Box, .length = box_length, .width = box_width, .wave = {}};
    }
    [[nodiscard]] static MonsterSpecialArea shockwave(MonsterShockwave shock) {
        return {.kind = Kind::Shockwave, .length = 0.0F, .width = 0.0F, .wave = shock};
    }
    [[nodiscard]] bool operator==(const MonsterSpecialArea&) const = default;
};

// The most spots one special may mark (a guard: every spot is a telegraph on every client).
inline constexpr std::uint32_t max_special_spots = 12;

// A special that marks several spots: at the start the server marks the feet of up to `max_marked` living players
// within `max_range` (the nearest first; the target is always among them), and every machine adds `extra_per_mark`
// spots on the line from the monster through each mark, alternately beyond it and before it, `spacing` metres apart.
struct MonsterSpecialSpots {
    std::uint32_t max_marked = 0;
    std::uint32_t extra_per_mark = 0;
    float spacing = 0.0F;

    [[nodiscard]] bool operator==(const MonsterSpecialSpots&) const = default;
};

// A special that takes the monster somewhere else (the Ironclaw Mole's burrow). Times are seconds from the special's
// start. At `move_at` the server puts the monster at the marked spot; from `intangible_from` to `intangible_until`
// nothing can hit it and bodies pass through it.
struct MonsterRelocate {
    float move_at = 0.0F;
    float intangible_from = 0.0F;
    float intangible_until = 0.0F;

    [[nodiscard]] bool operator==(const MonsterRelocate&) const = default;
};

// A kind's second attack, a special on a marked spot. When its target is between `min_range` and `max_range` away and
// its cooldown is over, it starts: the server marks spots (locked), every client draws the telegraph there until the
// hit, and at `hit_seconds` after the start everyone in the shape takes `damage` unless a wall stands between. Then it
// stands `recover_seconds` and waits a cooldown between cooldown_seconds[0] and [1] (picked per use from its name and
// count, alike on every run).
struct MonsterSpecial {
    std::uint32_t damage = 0;
    float min_range = 0.0F;
    float max_range = 0.0F;
    float hit_seconds = 0.0F;
    float recover_seconds = 0.0F;
    std::array<float, 2> cooldown_seconds{};
    // Metres around the mark that the hit reaches.
    float radius = 0.0F;
    MonsterMarkTelegraph telegraph{};
    std::optional<MonsterRelocate> relocate{};
    // Several marked spots (empty: one, on the target's feet).
    std::optional<MonsterSpecialSpots> spots{};
    MonsterSpecialAim aim = MonsterSpecialAim::feet();
    MonsterSpecialArea area = MonsterSpecialArea::circles();
    // Seconds between the hits of one spot and the next, nearest the monster first (0: every spot at hit_seconds).
    float stagger_seconds = 0.0F;

    // How many spots it may hit at most (its marks and their extras).
    [[nodiscard]] std::uint32_t most_spots() const;
    // Seconds from the start to its last damage: the last spot's staggered hit, or the shockwave reaching its radius.
    [[nodiscard]] float last_hit_seconds() const;
    // Every problem of the special's data (empty when valid), naming `owner`.
    [[nodiscard]] std::vector<std::string> problems(const std::string& owner, float reach) const;
    [[nodiscard]] bool operator==(const MonsterSpecial&) const = default;

private:
    [[nodiscard]] std::vector<std::string> shape_problems(const std::string& owner) const;
};

}  // namespace retreat::modules_monsters
