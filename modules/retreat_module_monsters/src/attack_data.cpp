// The checks and pure helpers of the attack data types (port of the `impl` blocks in `lib.rs`).
#include <array>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "problems.hpp"
#include "retreat_coresdk_math/trig.hpp"
#include "retreat_module_monsters/attacks.hpp"

namespace retreat::modules_monsters {

namespace {

constexpr float radians_per_degree = 0.017453292F;

}  // namespace

std::vector<std::string> MonsterProjectile::problems(const std::string& owner, float reach) const {
    std::vector<std::string> found;
    const auto positive = std::to_array<std::pair<const char*, float>>(
        {{"speed", speed}, {"radius", radius}, {"flight", flight}, {"glow", glow}});
    for (const auto& [field, value] : positive) {
        if (!is_positive(value)) {
            found.push_back(more_than_zero(owner, "projectile", field, value));
        }
    }
    const auto numbers = std::to_array<std::pair<const char*, float>>({{"muzzle_forward", muzzle_forward},
                                                                       {"muzzle_side", muzzle_side},
                                                                       {"muzzle_height", muzzle_height},
                                                                       {"launch_pitch_degrees", launch_pitch_degrees},
                                                                       {"launch_yaw_degrees", launch_yaw_degrees}});
    for (const auto& [field, value] : numbers) {
        if (!std::isfinite(value)) {
            found.push_back(owner + ": projectile." + field + " must be a number");
        }
    }
    if (std::isfinite(flight) && flight < reach) {
        found.push_back(owner + ": projectile.flight " + number_text(flight) + " is shorter than the attack's reach " +
                        number_text(reach));
    }
    return found;
}

std::vector<std::string> MonsterRanged::problems(const std::string& owner, float reach) const {
    std::vector<std::string> found;
    const auto positive =
        std::to_array<std::pair<const char*, float>>({{"keep_distance", keep_distance}, {"back_speed", back_speed}});
    for (const auto& [field, value] : positive) {
        if (!is_positive(value)) {
            found.push_back(more_than_zero(owner, "ranged", field, value));
        }
    }
    if (std::isfinite(keep_distance) && std::isfinite(reach) && keep_distance >= reach) {
        found.push_back(owner + ": ranged.keep_distance " + number_text(keep_distance) +
                        " must be below the attack's reach " + number_text(reach) + ", or it never attacks");
    }
    const auto from_projectile = projectile.problems(owner, reach);
    found.insert(found.end(), from_projectile.begin(), from_projectile.end());
    return found;
}

std::vector<std::string> MonsterStrike::problems(const std::string& owner) const {
    std::vector<std::string> found;
    const auto positive = std::to_array<std::pair<const char*, float>>({{"forward", forward}, {"radius", radius}});
    for (const auto& [field, value] : positive) {
        if (!is_positive(value)) {
            found.push_back(more_than_zero(owner, "strike", field, value));
        }
    }
    if (!std::isfinite(side)) {
        found.push_back(owner + ": strike.side must be a number");
    }
    return found;
}

std::pair<Vec3, float> MonsterStrike::aim(Vec3 forward_axis, Vec3 left) const {
    const Vec3 offset = forward_axis * forward + left * side;
    const float distance = coresdk_math::length(offset);
    return {Vec3{offset.x / distance, offset.y / distance, offset.z / distance}, distance};
}

std::vector<std::string> MonsterSweep::problems(const std::string& owner) const {
    std::vector<std::string> found;
    if (!(std::isfinite(reach) && reach > sweep_ball_radius)) {
        found.push_back(owner + ": sweep.reach must be more than the ball radius " + number_text(sweep_ball_radius) +
                        ", got " + number_text(reach));
    }
    const float arc = from_degrees - to_degrees;
    if (!(std::isfinite(from_degrees) && std::isfinite(to_degrees) && arc > 0.0F) || arc > 360.0F) {
        found.push_back(owner + ": sweep needs from_degrees above to_degrees, at most 360 apart, got " +
                        number_text(from_degrees) + " and " + number_text(to_degrees));
    }
    return found;
}

std::pair<Vec3, float> MonsterSweep::aim(Vec3 forward_axis, Vec3 left) const {
    const float middle = ((from_degrees + to_degrees) / 2.0F) * radians_per_degree;
    const Vec3 direction = forward_axis * coresdk_math::cosine(middle) + left * coresdk_math::sine(middle);
    return {direction, from_degrees - to_degrees};
}

std::vector<std::string> MonsterArea::problems(const std::string& owner, float reach) const {
    std::vector<std::string> found;
    const auto positive = std::to_array<std::pair<const char*, float>>({{"radius", radius},
                                                                        {"telegraph.opacity", telegraph.opacity},
                                                                        {"telegraph.rim", telegraph.rim},
                                                                        {"fragments.speed", fragments.speed},
                                                                        {"fragments.radius", fragments.radius},
                                                                        {"fragments.flight", fragments.flight},
                                                                        {"fragments.glow", fragments.glow}});
    for (const auto& [field, value] : positive) {
        if (!is_positive(value)) {
            found.push_back(more_than_zero(owner, "area", field, value));
        }
    }
    if (!is_unsigned(cooldown_seconds)) {
        found.push_back(zero_or_more(owner, "area", "cooldown_seconds", cooldown_seconds));
    }
    if (telegraph.opacity > 1.0F) {
        found.push_back(owner + ": area.telegraph.opacity must be at most 1, got " + number_text(telegraph.opacity));
    }
    if (telegraph.rim >= radius) {
        found.push_back(owner + ": area.telegraph.rim " + number_text(telegraph.rim) +
                        " must be narrower than the radius " + number_text(radius));
    }
    if (fragments.count == 0) {
        found.push_back(owner + ": area.fragments.count must be at least 1");
    }
    const auto numbers =
        std::to_array<std::pair<const char*, float>>({{"fragments.from_forward", fragments.from_forward},
                                                      {"fragments.from_side", fragments.from_side},
                                                      {"fragments.from_height", fragments.from_height},
                                                      {"fragments.pitch_degrees", fragments.pitch_degrees}});
    for (const auto& [field, value] : numbers) {
        if (!std::isfinite(value)) {
            found.push_back(owner + ": area." + field + " must be a number");
        }
    }
    if (std::isfinite(reach) && std::isfinite(radius) && reach > radius) {
        found.push_back(owner + ": attack.reach " + number_text(reach) + " is beyond area.radius " +
                        number_text(radius) + ": it would wind up at a player its burst cannot reach");
    }
    return found;
}

}  // namespace retreat::modules_monsters
