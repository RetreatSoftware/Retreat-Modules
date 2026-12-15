// The checks and pure helpers of the special data types (port of the `impl` blocks in `lib.rs`).
#include <array>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "problems.hpp"
#include "retreat_coresdk_math/scalar.hpp"
#include "retreat_module_monsters/specials.hpp"

namespace retreat::modules_monsters {

std::string MonsterSpecialAim::debug() const {
    switch (kind) {
        case Kind::Feet:
            return "Feet";
        case Kind::Ahead:
            return "Ahead { distance: " + number_text(distance) + " }";
        case Kind::Itself:
            return "Itself";
    }
    return "Feet";
}

std::uint32_t MonsterSpecial::most_spots() const {
    if (aim.kind == MonsterSpecialAim::Kind::Feet && spots) {
        return spots->max_marked * (1 + spots->extra_per_mark);
    }
    return 1;
}

float MonsterSpecial::last_hit_seconds() const {
    const std::uint32_t most = most_spots();
    const float staggered = hit_seconds + stagger_seconds * static_cast<float>(most > 0 ? most - 1 : 0);
    if (area.kind == MonsterSpecialArea::Kind::Shockwave) {
        return coresdk_math::max_of(staggered, hit_seconds + area.wave.travel_seconds(radius));
    }
    return staggered;
}

std::vector<std::string> MonsterSpecial::shape_problems(const std::string& owner) const {
    std::vector<std::string> found;
    if (aim.kind == MonsterSpecialAim::Kind::Ahead) {
        if (!is_positive(aim.distance)) {
            found.push_back(owner + ": special.aim Ahead needs a distance above 0, got " + number_text(aim.distance));
        }
    } else if (aim.kind != MonsterSpecialAim::Kind::Feet) {
        if (spots || relocate) {
            found.push_back(owner +
                            ": special.spots and special.relocate need aim Feet (they follow players' marks), got " +
                            aim.debug());
        }
    }
    if (area.kind == MonsterSpecialArea::Kind::Box) {
        if (!(is_positive(area.length) && is_positive(area.width))) {
            found.push_back(owner + ": special.area Box needs a length and a width above 0, got " +
                            number_text(area.length) + " x " + number_text(area.width));
        }
        if (most_spots() != 1 || aim.kind != MonsterSpecialAim::Kind::Ahead) {
            found.push_back(owner + ": special.area Box lies on one spot ahead: use aim Ahead and no spots");
        }
    } else if (area.kind == MonsterSpecialArea::Kind::Shockwave) {
        const MonsterShockwave& wave = area.wave;
        const bool positive = is_positive(wave.speed) && is_positive(wave.width) && is_positive(wave.opacity);
        if (!positive || wave.opacity > 1.0F || !(std::isfinite(wave.clear_height) && wave.clear_height >= 0.0F)) {
            found.push_back(owner +
                            ": special.area Shockwave needs a speed, a width and an opacity (up to 1) above 0 and a "
                            "clear height of 0 or more, got speed " +
                            number_text(wave.speed) + ", width " + number_text(wave.width) + ", opacity " +
                            number_text(wave.opacity) + ", clear_height " + number_text(wave.clear_height));
        }
        if (most_spots() != 1) {
            found.push_back(owner + ": special.area Shockwave grows from one spot: no spots");
        }
    }
    if (!is_unsigned(stagger_seconds)) {
        found.push_back(owner + ": special.stagger_seconds must be 0 or more, got " + number_text(stagger_seconds));
    }
    const float last = last_hit_seconds();
    if (last > hit_seconds + recover_seconds + 1e-4F) {
        found.push_back(owner + ": its last damage at " + number_text(last) + " s comes after the recovery ends at " +
                        number_text(hit_seconds + recover_seconds) +
                        " s: lengthen recover_seconds or shorten the stagger or the shockwave");
    }
    if (telegraph.crystals) {
        const MonsterCrystals& crystals = *telegraph.crystals;
        const bool positive = is_positive(crystals.height) && is_positive(crystals.width) &&
                              is_positive(crystals.rise_seconds) && is_positive(crystals.glow);
        if (crystals.count == 0 || !positive || !is_unsigned(crystals.rest_seconds)) {
            found.push_back(owner +
                            ": special.telegraph.crystals needs at least one crystal, a height, a width, rise seconds "
                            "and a glow above 0 and rest seconds of 0 or more, got count " +
                            std::to_string(crystals.count) + ", height " + number_text(crystals.height) + ", width " +
                            number_text(crystals.width) + ", rise_seconds " + number_text(crystals.rise_seconds) +
                            ", rest_seconds " + number_text(crystals.rest_seconds) + ", glow " +
                            number_text(crystals.glow));
        }
    }
    return found;
}

std::vector<std::string> MonsterSpecial::problems(const std::string& owner, float reach) const {
    std::vector<std::string> found;
    const bool boxed = area.kind == MonsterSpecialArea::Kind::Box;
    // A box's size is its own; its radius is unused.
    const float checked_radius = boxed ? 1.0F : radius;
    const auto positive = std::to_array<std::pair<const char*, float>>({{"max_range", max_range},
                                                                        {"hit_seconds", hit_seconds},
                                                                        {"radius", checked_radius},
                                                                        {"telegraph.opacity", telegraph.opacity},
                                                                        {"telegraph.rim", telegraph.rim}});
    for (const auto& [field, value] : positive) {
        if (!is_positive(value)) {
            found.push_back(more_than_zero(owner, "special", field, value));
        }
    }
    const auto unsigned_fields =
        std::to_array<std::pair<const char*, float>>({{"min_range", min_range},
                                                      {"recover_seconds", recover_seconds},
                                                      {"cooldown_seconds[0]", cooldown_seconds[0]},
                                                      {"telegraph.crack_glow", telegraph.crack_glow}});
    for (const auto& [field, value] : unsigned_fields) {
        if (!is_unsigned(value)) {
            found.push_back(zero_or_more(owner, "special", field, value));
        }
    }
    if (!(std::isfinite(cooldown_seconds[1]) && cooldown_seconds[1] >= cooldown_seconds[0])) {
        found.push_back(owner + ": special.cooldown_seconds must be [low, high] with high >= low, got [" +
                        number_text(cooldown_seconds[0]) + ", " + number_text(cooldown_seconds[1]) + "]");
    }
    if (min_range >= max_range) {
        found.push_back(owner + ": special.min_range " + number_text(min_range) + " must be below max_range " +
                        number_text(max_range));
    }
    if (min_range < reach) {
        found.push_back(owner + ": special.min_range " + number_text(min_range) +
                        " is inside the basic attack's reach " + number_text(reach) +
                        ": in reach it swings, so start the special farther out");
    }
    const float narrowest = boxed ? coresdk_math::min_of(area.length, area.width) / 2.0F : radius;
    if (telegraph.opacity > 1.0F || telegraph.rim >= narrowest) {
        found.push_back(owner + ": special.telegraph needs an opacity up to 1 and a rim narrower than the area (" +
                        number_text(narrowest) + " m), got opacity " + number_text(telegraph.opacity) + ", rim " +
                        number_text(telegraph.rim));
    }
    const auto shape = shape_problems(owner);
    found.insert(found.end(), shape.begin(), shape.end());
    if (telegraph.cracks > 0 && !is_positive(telegraph.crack_width)) {
        found.push_back(owner + ": special.telegraph.crack_width must be more than 0 with cracks, got " +
                        number_text(telegraph.crack_width));
    }
    if (spots) {
        const std::uint32_t total = spots->max_marked * (1 + spots->extra_per_mark);
        if (spots->max_marked == 0 || total > max_special_spots) {
            found.push_back(owner + ": special.spots needs 1 to " + std::to_string(max_special_spots) +
                            " spots in all (max_marked x (1 + extra_per_mark)), got max_marked " +
                            std::to_string(spots->max_marked) + ", extra_per_mark " +
                            std::to_string(spots->extra_per_mark));
        }
        if (spots->extra_per_mark > 0 && !is_positive(spots->spacing)) {
            found.push_back(owner + ": special.spots.spacing must be more than 0 with extra spots, got " +
                            number_text(spots->spacing));
        }
        if (relocate) {
            found.push_back(owner + ": special has `spots` and `relocate`: it cannot move to several marks");
        }
    }
    if (telegraph.rockfall) {
        const MonsterRockfall& rocks = *telegraph.rockfall;
        const bool ordered = rocks.from_seconds >= 0.0F && rocks.from_seconds < hit_seconds;
        const bool sized = rocks.height > 0.0F && rocks.size > 0.0F && rocks.rocks > 0;
        const bool after_ok = is_unsigned(rocks.rest_seconds) && is_unsigned(rocks.dust_seconds) &&
                              is_unsigned(rocks.dust_opacity) && rocks.dust_opacity <= 1.0F;
        const bool finite = std::isfinite(rocks.height) && std::isfinite(rocks.size);
        if (!(ordered && sized && after_ok && finite)) {
            found.push_back(owner + ": special.telegraph.rockfall needs 0 <= from_seconds < hit_seconds " +
                            number_text(hit_seconds) +
                            ", a height, a size, at least one rock, rest and dust seconds >= 0 and a dust opacity in "
                            "0..=1, got from_seconds " +
                            number_text(rocks.from_seconds) + ", height " + number_text(rocks.height) + ", rocks " +
                            std::to_string(rocks.rocks));
        }
    }
    if (relocate) {
        const auto times =
            std::to_array<std::pair<const char*, float>>({{"move_at", relocate->move_at},
                                                          {"intangible_from", relocate->intangible_from},
                                                          {"intangible_until", relocate->intangible_until}});
        bool bad_time = false;
        for (const auto& entry : times) {
            bad_time = bad_time || !is_unsigned(entry.second);
        }
        const bool ordered = relocate->intangible_from <= relocate->move_at &&
                             relocate->move_at <= relocate->intangible_until &&
                             relocate->intangible_until <= hit_seconds;
        if (bad_time || !ordered) {
            found.push_back(owner +
                            ": special.relocate needs 0 <= intangible_from <= move_at <= intangible_until <= "
                            "hit_seconds " +
                            number_text(hit_seconds) +
                            " (it moves while nothing can hit it, and is solid again by the hit), got move_at " +
                            number_text(relocate->move_at) + ", intangible_from " +
                            number_text(relocate->intangible_from) + ", intangible_until " +
                            number_text(relocate->intangible_until));
        }
    }
    return found;
}

}  // namespace retreat::modules_monsters
