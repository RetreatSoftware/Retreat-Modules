// The behaviour rule `decide`, `pick_special` and `swing_shape` (port of the pure part of `brain.rs`).
#include "retreat_module_monsters/decide.hpp"

#include <algorithm>
#include <cmath>

#include "flat.hpp"
#include "retreat_coresdk_math/scalar.hpp"

namespace retreat::modules_monsters {

namespace {

// How near home counts as home.
constexpr float home_tolerance = 0.6F;

// Where a ranged monster backs away to: straight away from `target`, far enough to be its keep_distance away with a
// metre to spare (a short goal, found again every tick).
Vec3 backing_away_to(const Senses& senses, Vec3 target) {
    const float keep = senses.keep_distance.value_or(0.0F);
    const Vec3 away = try_normalize(level(senses.position - target)).value_or(Vec3{0.0F, 0.0F, 1.0F});
    const float distance = flat_distance(senses.position, target);
    return senses.position + away * (coresdk_math::max_of(keep - distance, 0.0F) + 1.0F);
}

// Stands where it is, facing the target.
Decision stand(const Senses& senses, Mode mode, std::uint32_t timer) {
    return Decision{.mode = mode, .timer = timer, .walk_to = std::nullopt, .face = senses.target};
}

// Goes home, looking there.
Decision go_home(const Senses& senses) {
    Decision decision = stand(senses, Mode::Return, 0);
    decision.walk_to = senses.home;
    decision.face = senses.home;
    return decision;
}

Decision decide_windup(const Senses& senses) {
    Decision decision = senses.timer > 1
                            ? stand(senses, Mode::Windup, senses.timer - 1)
                            : stand(senses, Mode::Recover, std::max<std::uint32_t>(senses.recover_ticks, 1));
    if (senses.timer <= 1) {
        decision.swing = true;
    }
    // A committed aim does not turn through the wind-up or the hit.
    if (senses.commit_aim) {
        decision.face = std::nullopt;
    }
    return decision;
}

Decision decide_special(const Senses& senses) {
    // The special's target spot was locked at its start: it never turns until the hit.
    if (senses.timer > 1) {
        Decision decision = stand(senses, Mode::Special, senses.timer - 1);
        decision.face = std::nullopt;
        return decision;
    }
    const std::uint32_t recover = senses.special ? senses.special->recover_ticks : 1;
    Decision decision = stand(senses, Mode::SpecialRecover, std::max<std::uint32_t>(recover, 1));
    decision.face = std::nullopt;
    decision.special_hit = true;
    return decision;
}

Decision decide_return(const Senses& senses) {
    if (flat_distance(senses.position, senses.home) <= home_tolerance) {
        Decision decision = stand(senses, Mode::Idle, 0);
        decision.heal = true;
        decision.face = std::nullopt;
        return decision;
    }
    return go_home(senses);
}

// Idle, Chase and Back: the choices in the order of the Rust match arms.
Decision decide_resting_or_chasing(const Senses& senses) {
    const bool leashed = flat_distance(senses.position, senses.home) > senses.leash;
    if (!senses.target) {
        if (flat_distance(senses.position, senses.home) > home_tolerance) {
            return go_home(senses);
        }
        return stand(senses, Mode::Idle, 0);
    }
    const Vec3 target = *senses.target;
    const float distance = flat_distance(senses.position, target);
    if (leashed) {
        return go_home(senses);
    }
    // First sight from rest: it notices before anything else.
    if (senses.mode == Mode::Idle && senses.notice_ticks > 0) {
        return stand(senses, Mode::Notice, senses.notice_ticks);
    }
    // Its special is ready and the player in its band: it marks the player's spot.
    if (senses.special && senses.special->ready && senses.special->min_range <= distance &&
        distance <= senses.special->max_range) {
        return stand(senses, Mode::Special, std::max<std::uint32_t>(senses.special->hit_ticks, 1));
    }
    // A ranged monster keeps its distance: too near, it backs straight away from the player (facing it).
    if (senses.keep_distance && distance < *senses.keep_distance) {
        Decision decision = stand(senses, Mode::Back, 0);
        decision.walk_to = backing_away_to(senses, target);
        return decision;
    }
    // In reach while its last burst cools down: it stands facing the player.
    if (senses.cooling && distance <= senses.reach) {
        return stand(senses, Mode::Chase, 0);
    }
    if (distance <= senses.reach) {
        return stand(senses, Mode::Windup, std::max<std::uint32_t>(senses.windup_ticks, 1));
    }
    Decision decision = stand(senses, Mode::Chase, 0);
    decision.walk_to = target;
    return decision;
}

}  // namespace

Decision decide(const Senses& senses) {
    switch (senses.mode) {
        case Mode::Windup:
            return decide_windup(senses);
        case Mode::Recover:
            return senses.timer > 1 ? stand(senses, Mode::Recover, senses.timer - 1) : stand(senses, Mode::Chase, 0);
        case Mode::Special:
            return decide_special(senses);
        case Mode::SpecialRecover:
            return senses.timer > 1 ? stand(senses, Mode::SpecialRecover, senses.timer - 1)
                                    : stand(senses, Mode::Chase, 0);
        case Mode::Notice:
            if (!senses.target) {
                return stand(senses, Mode::Idle, 0);
            }
            return senses.timer > 1 ? stand(senses, Mode::Notice, senses.timer - 1) : stand(senses, Mode::Chase, 0);
        case Mode::Return:
            return decide_return(senses);
        case Mode::Idle:
        case Mode::Chase:
        case Mode::Back:
            return decide_resting_or_chasing(senses);
    }
    return stand(senses, Mode::Idle, 0);
}

std::optional<std::size_t> pick_special(const std::vector<MonsterSpecial>& specials,
                                        const std::vector<std::uint32_t>& cooldowns, std::uint32_t gap,
                                        float distance) {
    if (gap > 0) {
        return std::nullopt;
    }
    for (std::size_t index = 0; index < specials.size(); ++index) {
        const std::uint32_t cooldown = index < cooldowns.size() ? cooldowns[index] : 0;
        if (cooldown == 0 && specials[index].min_range <= distance && distance <= specials[index].max_range) {
            return index;
        }
    }
    return std::nullopt;
}

namespace {
// Rays across an arc, one per 12 degrees; a negative, NaN or huge arc saturates like Rust's `as u32`.
std::uint32_t rays_for_arc(float arc_degrees) {
    const float count = std::ceil(arc_degrees / 12.0F);
    if (!(count > 0.0F)) {
        return 0;
    }
    return static_cast<std::uint32_t>(std::min(count, 4294967040.0F));
}
}  // namespace

SwingShape swing_shape(const MonsterKind& kind, Vec3 forward, Vec3 left) {
    if (kind.sweep) {
        const auto [direction, arc] = kind.sweep->aim(forward, left);
        return SwingShape{.forward = direction,
                          .arc_degrees = arc,
                          .reach = kind.sweep->reach - sweep_ball_radius,
                          .radius = sweep_ball_radius,
                          .rays = rays_for_arc(arc) + 1};
    }
    if (kind.strike) {
        const auto [direction, distance] = kind.strike->aim(forward, left);
        return SwingShape{
            .forward = direction, .arc_degrees = 0.0F, .reach = distance, .radius = kind.strike->radius, .rays = 1};
    }
    return SwingShape{.forward = forward,
                      .arc_degrees = kind.attack.arc_degrees,
                      .reach = kind.attack.reach + 0.3F,
                      .radius = 0.3F,
                      .rays = rays_for_arc(kind.attack.arc_degrees) + 1};
}

}  // namespace retreat::modules_monsters
