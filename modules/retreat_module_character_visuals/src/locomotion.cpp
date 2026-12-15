// Port of `locomotion.rs` and the pure half of `remote_facing.rs`.
#include "retreat_module_character_visuals/locomotion.hpp"

#include <algorithm>
#include <cmath>

#include "retreat_coresdk_math/trig.hpp"

namespace retreat::modules_character_visuals {

namespace {

// Playback speeds are rounded to this step, so tiny speed changes do not restate the animation.
constexpr float rate_step = 0.1F;

[[nodiscard]] float ground_speed(coresdk_math::Vec3 velocity) {
    return std::sqrt((velocity.x * velocity.x) + (velocity.z * velocity.z));
}

}  // namespace

std::string_view locomotion_name(Locomotion doing) {
    switch (doing) {
        case Locomotion::Idle:
            return "idle";
        case Locomotion::Walk:
            return "walk";
        case Locomotion::Run:
            return "run";
        case Locomotion::Air:
            return "air";
    }
    return "idle";
}

Locomotion locomotion_of(coresdk_math::Vec3 velocity, std::optional<bool> grounded,
                         const CharacterVisualsConfig& config) {
    const bool airborne = grounded ? !*grounded : std::abs(velocity.y) > config.air_vertical_speed;
    const float speed = ground_speed(velocity);
    if (airborne) {
        return Locomotion::Air;
    }
    if (speed < config.idle_below) {
        return Locomotion::Idle;
    }
    return speed < config.run_from ? Locomotion::Walk : Locomotion::Run;
}

float facing_of(coresdk_math::Vec3 velocity, float previous, const CharacterVisualsConfig& config) {
    if (ground_speed(velocity) < config.idle_below) {
        return previous;
    }
    return coresdk_math::arctangent2(-velocity.x, -velocity.z);
}

float facing_of_drawn_movement(coresdk_math::Vec3 from, coresdk_math::Vec3 to, float seconds, float previous,
                               const CharacterVisualsConfig& config) {
    const float x = to.x - from.x;
    const float y = to.y - from.y;
    const float z = to.z - from.z;
    if (seconds <= 0.0F || std::sqrt((x * x) + (y * y) + (z * z)) > config.smoothing.snap_distance) {
        return previous;
    }
    return facing_of({x / seconds, y / seconds, z / seconds}, previous, config);
}

std::vector<engine_api::ClipPlayback> clips_for(const CharacterModel& model, Locomotion doing,
                                                coresdk_math::Vec3 velocity) {
    const Clip* clip = &model.idle;
    if (doing == Locomotion::Walk) {
        clip = &model.walk;
    } else if (doing == Locomotion::Run) {
        clip = &model.run;
    } else if (doing == Locomotion::Air) {
        clip = &model.air;
    }
    const float pace = clip->matched_speed ? ground_speed(velocity) / *clip->matched_speed : 1.0F;
    const float rate = std::round((clip->rate * pace) / rate_step) * rate_step;
    engine_api::ClipPlayback playback = engine_api::ClipPlayback::loop(clip->name);
    playback.speed = std::clamp(rate, 0.0F, engine_api::max_clip_speed);
    return {playback};
}

}  // namespace retreat::modules_character_visuals
