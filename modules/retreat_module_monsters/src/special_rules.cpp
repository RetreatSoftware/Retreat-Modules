// The pure rules of a special that the simulation depends on (port of the pure functions of `special.rs`).
#include "retreat_module_monsters/special_rules.hpp"

#include <algorithm>
#include <cmath>
#include <compare>
#include <limits>
#include <numbers>

#include "flat.hpp"
#include "retreat_coresdk_math/scalar.hpp"
#include "retreat_coresdk_math/trig.hpp"

namespace retreat::modules_monsters {

namespace {

// A point on the ground plane (x, z).
struct Flat {
    float x = 0.0F;
    float y = 0.0F;
};

Flat flat(Vec3 point) {
    return {.x = point.x, .y = point.z};
}

float flat_gap(Flat a, Flat b) {
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    return std::sqrt((dx * dx) + (dy * dy));
}

// The unit direction from `from` to `to` on the ground plane; +Z (0, 1) when they coincide.
Flat direction_or_z(Vec3 from, Vec3 to) {
    const float dx = to.x - from.x;
    const float dz = to.z - from.z;
    const float length = std::sqrt((dx * dx) + (dz * dz));
    const float reciprocal = 1.0F / length;
    if (std::isfinite(reciprocal) && reciprocal > 0.0F) {
        return {.x = dx * reciprocal, .y = dz * reciprocal};
    }
    return {.x = 0.0F, .y = 1.0F};
}

// A number from `name` and `count`, the same on every machine and platform (FNV-1a).
std::uint32_t mix(const std::string& name, std::uint32_t count) {
    std::uint32_t hash = 0x811c9dc5U;
    for (const char character : name) {
        hash ^= static_cast<std::uint8_t>(character);
        hash *= 0x01000193U;
    }
    for (int shift = 0; shift < 32; shift += 8) {
        hash ^= (count >> shift) & 0xFFU;
        hash *= 0x01000193U;
    }
    return hash;
}

bool total_less(float a, float b) {
    return std::strong_order(a, b) < 0;
}

}  // namespace

float special_cooldown_seconds(const MonsterSpecial& special, const std::string& name, std::uint32_t count) {
    const float low = special.cooldown_seconds[0];
    const float high = special.cooldown_seconds[1];
    const float share = static_cast<float>(mix(name, count) % 1001U) / 1000.0F;
    return low + (high - low) * share;
}

std::vector<Vec3> marked_players(const std::optional<MonsterSpecialSpots>& spots, float max_range, Vec3 monster,
                                 Vec3 target, const std::vector<Vec3>& players) {
    std::vector<Vec3> marked{target};
    if (!spots) {
        return marked;
    }
    std::vector<std::pair<float, Vec3>> others;
    for (const Vec3& at : players) {
        if (at == target) {
            continue;
        }
        const float distance = flat_gap(flat(at), flat(monster));
        if (distance <= max_range) {
            others.emplace_back(distance, at);
        }
    }
    std::ranges::stable_sort(others, [](const auto& a, const auto& b) { return total_less(a.first, b.first); });
    const std::size_t take = spots->max_marked > 0 ? spots->max_marked - 1 : 0;
    for (std::size_t index = 0; index < others.size() && index < take; ++index) {
        marked.push_back(others[index].second);
    }
    return marked;
}

std::vector<Vec3> special_spots(const std::optional<MonsterSpecialSpots>& spots, Vec3 monster,
                                const std::vector<Vec3>& marks) {
    std::vector<Vec3> all;
    for (const Vec3& mark : marks) {
        all.push_back(mark);
        if (!spots) {
            continue;
        }
        const Flat line = direction_or_z(monster, mark);
        for (std::uint32_t extra = 1; extra <= spots->extra_per_mark; ++extra) {
            const std::uint32_t pair_number = (extra + 1U) / 2U;
            const auto steps = static_cast<float>(pair_number);
            const float side = extra % 2 == 1 ? 1.0F : -1.0F;
            const float offset_x = line.x * spots->spacing * steps * side;
            const float offset_z = line.y * spots->spacing * steps * side;
            all.push_back(mark + Vec3{offset_x, 0.0F, offset_z});
        }
    }
    return all;
}

std::vector<Vec3> special_marks(const MonsterSpecial& special, Vec3 feet, Vec3 target_feet,
                                const std::vector<Vec3>& players_feet) {
    switch (special.aim.kind) {
        case MonsterSpecialAim::Kind::Feet:
            return marked_players(special.spots, special.max_range, feet, target_feet, players_feet);
        case MonsterSpecialAim::Kind::Ahead: {
            const Flat line = direction_or_z(feet, target_feet);
            return {feet + Vec3{line.x, 0.0F, line.y} * special.aim.distance};
        }
        case MonsterSpecialAim::Kind::Itself:
            return {feet};
    }
    return {feet};
}

std::vector<Vec3> spots_in_order(const MonsterSpecial& special, Vec3 feet, const std::vector<Vec3>& marks) {
    std::vector<Vec3> spots = special_spots(special.spots, feet, marks);
    if (special.stagger_seconds > 0.0F) {
        std::ranges::stable_sort(spots, [&](const Vec3& a, const Vec3& b) {
            return total_less(flat_gap(flat(a), flat(feet)), flat_gap(flat(b), flat(feet)));
        });
    }
    return spots;
}

float spot_hit_seconds(const MonsterSpecial& special, std::size_t index) {
    return special.hit_seconds + special.stagger_seconds * static_cast<float>(index);
}

bool in_special_box(Vec3 feet, Vec3 spot, float length, float width, Vec3 point) {
    const Flat along = direction_or_z(feet, spot);
    const Flat across{.x = -along.y, .y = along.x};
    const float offset_x = point.x - spot.x;
    const float offset_z = point.z - spot.z;
    const float along_distance = (offset_x * along.x) + (offset_z * along.y);
    const float across_distance = (offset_x * across.x) + (offset_z * across.y);
    return std::fabs(along_distance) <= length / 2.0F && std::fabs(across_distance) <= width / 2.0F;
}

float special_box_yaw(Vec3 feet, Vec3 spot) {
    const Flat along = direction_or_z(feet, spot);
    return coresdk_math::arctangent2(along.x, along.y);
}

std::optional<float> shockwave_front(const MonsterShockwave& wave, float radius, float since_hit) {
    if (since_hit < 0.0F) {
        return std::nullopt;
    }
    const float front = wave.speed * since_hit;
    if (front <= radius + 1e-4F) {
        return coresdk_math::min_of(front, radius);
    }
    return std::nullopt;
}

bool shockwave_reaches(const MonsterShockwave& wave, Vec3 centre, float front, Vec3 feet) {
    const float distance = flat_gap(flat(feet), flat(centre));
    const bool in_band = distance <= front && distance >= front - wave.width;
    return in_band && feet.y - centre.y <= wave.clear_height;
}

float escape_distance(const std::vector<Vec3>& spots, float radius, Vec3 from) {
    constexpr std::uint32_t directions = 32;
    constexpr float step = 0.05F;
    const auto inside = [&](Flat point) {
        return std::ranges::any_of(spots, [&](const Vec3& spot) { return flat_gap(flat(spot), point) <= radius; });
    };
    constexpr float tau = 2.0F * std::numbers::pi_v<float>;
    float best = std::numeric_limits<float>::infinity();
    for (std::uint32_t index = 0; index < directions; ++index) {
        const float angle = tau * static_cast<float>(index) / static_cast<float>(directions);
        const Flat direction{.x = coresdk_math::cosine(angle), .y = coresdk_math::sine(angle)};
        float walked = 0.0F;
        while (walked <= 20.0F) {
            const Flat point{.x = from.x + direction.x * walked, .y = from.z + direction.y * walked};
            if (!inside(point)) {
                best = coresdk_math::min_of(best, walked);
                break;
            }
            walked += step;
        }
    }
    return best;
}

float special_drawn_until(const MonsterSpecial& special, std::size_t spots) {
    const float last_hit = spot_hit_seconds(special, spots > 0 ? spots - 1 : 0);
    const MonsterMarkTelegraph& telegraph = special.telegraph;
    float after = 0.0F;
    if (telegraph.rockfall) {
        after = coresdk_math::max_of(after, telegraph.rockfall->after_hit_seconds());
    }
    if (telegraph.crystals) {
        after = coresdk_math::max_of(after, telegraph.crystals->after_hit_seconds());
    }
    if (special.area.kind == MonsterSpecialArea::Kind::Box) {
        after = coresdk_math::max_of(after, box_flash_seconds);
    } else if (special.area.kind == MonsterSpecialArea::Kind::Shockwave) {
        after = coresdk_math::max_of(after, special.area.wave.travel_seconds(special.radius));
    }
    return last_hit + after;
}

}  // namespace retreat::modules_monsters
