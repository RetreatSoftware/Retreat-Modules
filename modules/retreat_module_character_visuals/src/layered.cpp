// The data half of `layered.rs`: clip lookups, `validate` and the pure picking rules.
#include "retreat_module_character_visuals/layered.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>

#include "retreat_coresdk_math/trig.hpp"
#include "retreat_engine_api/number_text.hpp"

namespace retreat::modules_character_visuals {

namespace {

// Rust's `f32::to_degrees` multiplies by this.
constexpr float degrees_per_radian = 57.2957795130823208767981548141051703F;

using NamedClip = std::pair<std::string_view, std::string_view>;  // field, clip

// Every clip name the rules use, with the field it comes from. The views point into `animations`.
[[nodiscard]] std::vector<NamedClip> named_clips(const LayeredAnimations& animations) {
    const LayeredAnimations& a = animations;
    std::vector<NamedClip> named{
        {"idle", a.idle},
        {"walk", a.walk},
        {"sprint", a.sprint},
        {"block_raise", a.block_raise},
        {"block_hold", a.block_hold},
        {"jump_start", a.jump_start},
        {"jump_air", a.jump_air},
        {"jump_land", a.jump_land},
        {"hit", a.hit},
        {"death", a.death},
        {"cast", a.cast},
        {"buff", a.buff},
    };
    for (const auto& [field, gait] : {std::pair{"jog", &a.jog}, std::pair{"run", &a.run}}) {
        for (const std::string* clip : {&gait->forward, &gait->back, &gait->left, &gait->right}) {
            named.emplace_back(field, *clip);
        }
    }
    for (const std::string* clip : {&a.dodge.forward, &a.dodge.back, &a.dodge.left, &a.dodge.right}) {
        named.emplace_back("dodge", *clip);
    }
    for (const auto& [field, weapon] :
         {std::pair{"bare_hands", &a.bare_hands}, std::pair{"one_handed", &a.one_handed},
          std::pair{"two_handed", &a.two_handed}, std::pair{"bow", &a.bow}, std::pair{"staff", &a.staff}}) {
        named.emplace_back(field, weapon->stance);
        for (const std::string& attack : weapon->attacks) {
            named.emplace_back(field, attack);
        }
    }
    return named;
}

[[nodiscard]] std::expected<void, std::string> validate_numbers(const LayeredAnimations& a) {
    const std::array<std::pair<std::string_view, float>, 4> limits{{{"walk_from", a.walk_from},
                                                                    {"jog_from", a.jog_from},
                                                                    {"run_from", a.run_from},
                                                                    {"sprint_from", a.sprint_from}}};
    const bool positive = std::ranges::all_of(
        limits, [](const auto& limit) { return std::isfinite(limit.second) && limit.second > 0.0F; });
    if (!positive || !(a.walk_from < a.jog_from && a.jog_from < a.run_from && a.run_from < a.sprint_from)) {
        std::string listed;
        for (const auto& [field, speed] : limits) {
            listed +=
                std::format("{}(\"{}\", {})", listed.empty() ? "" : ", ", field, engine_api::display_number(speed));
        }
        return std::unexpected(std::format("gait speeds must be more than 0 and rising: [{}]", listed));
    }
    const std::array<std::pair<std::string_view, float>, 5> speeds{{{"walk_speed", a.walk_speed},
                                                                    {"jog.speed", a.jog.speed},
                                                                    {"run.speed", a.run.speed},
                                                                    {"sprint_speed", a.sprint_speed},
                                                                    {"crossfade_seconds", a.crossfade_seconds}}};
    for (const auto& [field, speed] : speeds) {
        if (!(std::isfinite(speed) && speed > 0.0F)) {
            return std::unexpected(
                std::format("{} must be more than 0, got {}", field, engine_api::display_number(speed)));
        }
    }
    return {};
}

}  // namespace

std::string_view WeaponClips::attack(std::uint32_t step) const {
    if (attacks.empty()) {
        return {};
    }
    return attacks[step % attacks.size()];
}

const ClipInfo* LayeredAnimations::clip(std::string_view name) const {
    const auto found = std::ranges::find(clips, name, &ClipInfo::name);
    return found == clips.end() ? nullptr : &*found;
}

float LayeredAnimations::duration(std::string_view name) const {
    const ClipInfo* found = clip(name);
    return found == nullptr ? 1.0F : found->duration;
}

bool LayeredAnimations::looping(std::string_view name) const {
    const ClipInfo* found = clip(name);
    return found != nullptr && found->looping;
}

const WeaponClips& LayeredAnimations::weapon(std::optional<gameplay_api::WeaponStyle> style) const {
    if (!style) {
        return bare_hands;
    }
    switch (*style) {
        case gameplay_api::WeaponStyle::OneHanded:
            return one_handed;
        case gameplay_api::WeaponStyle::TwoHanded:
            return two_handed;
        case gameplay_api::WeaponStyle::Bow:
            return bow;
        case gameplay_api::WeaponStyle::Staff:
            return staff;
    }
    return bare_hands;
}

std::expected<void, std::string> LayeredAnimations::validate() const {
    for (const auto& [field, weapon_clips] :
         {std::pair{"bare_hands", &bare_hands}, std::pair{"one_handed", &one_handed},
          std::pair{"two_handed", &two_handed}, std::pair{"bow", &bow}, std::pair{"staff", &staff}}) {
        if (weapon_clips->attacks.empty()) {
            return std::unexpected(std::format("{}: attacks must name at least one clip", field));
        }
    }
    for (const auto& [field, name] : named_clips(*this)) {
        if (clip(name) == nullptr) {
            return std::unexpected(
                std::format("{}: clip `{}` is not in the clip list of `{}`", field, name, clips_file));
        }
    }
    for (const ClipInfo& info : clips) {
        if (!(std::isfinite(info.duration) && info.duration > 0.0F)) {
            return std::unexpected(std::format("clip `{}`: duration must be more than 0", info.name));
        }
    }
    for (const std::string* mask : {&arms_mask, &upper_mask}) {
        if (std::ranges::find(masks, *mask, &engine_api::BoneMask::name) == masks.end()) {
            return std::unexpected(std::format("mask `{}` is not in the masks list", *mask));
        }
    }
    return validate_numbers(*this);
}

std::string_view layer_name(AnimationLayer layer) {
    switch (layer) {
        case AnimationLayer::Base:
            return "base";
        case AnimationLayer::Arms:
            return "arms";
        case AnimationLayer::Upper:
            return "upper";
    }
    return "base";
}

std::optional<Action> combo_attack_action(const ClipInfo& clip, float windup, float recover) {
    const float hit = clip.hit_time;
    if (!(hit > 0.0F && hit < clip.duration && windup > 0.0F && recover > 0.0F)) {
        return std::nullopt;
    }
    Action action = Action::once(clip.name, std::clamp(hit / windup, 0.25F, 8.0F));
    action.split = ActionSplit{.hit_time = hit, .after_rate = std::clamp((clip.duration - hit) / recover, 0.1F, 4.0F)};
    return action;
}

coresdk_math::Vec2 relative_ground_velocity(coresdk_math::Vec3 velocity, float facing) {
    const float sine = coresdk_math::sine(facing);
    const float cosine = coresdk_math::cosine(facing);
    // Forward is (-sin, -cos) and right is (cos, -sin) on the (x, z) plane.
    return {(velocity.x * cosine) + (velocity.z * -sine), (velocity.x * -sine) + (velocity.z * -cosine)};
}

std::array<float, 4> direction_weights(coresdk_math::Vec2 relative) {
    if ((relative.x * relative.x) + (relative.y * relative.y) < 1e-8F) {
        return {1.0F, 0.0F, 0.0F, 0.0F};
    }
    // 0 forward, 90 right, 180 back, 270 left (degrees clockwise from forward).
    float degrees = std::fmod(coresdk_math::arctangent2(relative.x, relative.y) * degrees_per_radian, 360.0F);
    if (degrees < 0.0F) {
        degrees += 360.0F;
    }
    // A tiny negative angle wraps to exactly 360: the share is taken within the sector, so it stays in 0..1.
    const float sector = degrees / 90.0F;
    const float share = sector - std::floor(sector);
    const auto lower = static_cast<std::size_t>(std::clamp(std::floor(sector), 0.0F, 4.0F)) % 4;
    const std::size_t upper = (lower + 1) % 4;
    std::array<float, 4> weights{};
    weights.at(lower) = 1.0F - share;
    weights.at(upper) += share;
    return weights;
}

std::string_view dodge_clip(const LayeredAnimations& animations, coresdk_math::Vec2 direction) {
    if (std::abs(direction.x) > std::abs(direction.y)) {
        return direction.x > 0.0F ? animations.dodge.right : animations.dodge.left;
    }
    return direction.y < 0.0F ? animations.dodge.back : animations.dodge.forward;
}

std::optional<GaitChoice> gait_for(const LayeredAnimations& animations, float speed, coresdk_math::Vec2 relative) {
    if (speed < animations.walk_from) {
        return std::nullopt;
    }
    const std::array<float, 4> weights = direction_weights(relative);
    const bool mostly_forward = weights[0] >= 0.75F;
    const auto single = [&](const std::string& clip, float gait_speed) {
        return GaitChoice{.clips = {{clip, 1.0F}}, .rate = speed / gait_speed, .cycle = animations.duration(clip)};
    };
    const auto directional = [&](const DirectionalGait& gait) {
        GaitChoice choice{.clips = {}, .rate = speed / gait.speed, .cycle = animations.duration(gait.forward)};
        const std::array<const std::string*, 4> clips{&gait.forward, &gait.right, &gait.back, &gait.left};
        for (std::size_t way = 0; way < clips.size(); ++way) {
            if (weights.at(way) > 0.0F) {
                choice.clips.emplace_back(*clips.at(way), weights.at(way));
            }
        }
        return choice;
    };
    GaitChoice choice;
    if (speed < animations.jog_from) {
        choice = mostly_forward ? single(animations.walk, animations.walk_speed) : directional(animations.jog);
    } else if (speed < animations.run_from) {
        choice = directional(animations.jog);
    } else if (speed < animations.sprint_from || !mostly_forward) {
        choice = directional(animations.run);
    } else {
        choice = single(animations.sprint, animations.sprint_speed);
    }
    choice.rate = std::clamp(choice.rate, 0.1F, 4.0F);
    return choice;
}

}  // namespace retreat::modules_character_visuals
