// The checks and pure helpers of the looks data types (port of the `impl` blocks of `lib.rs`).
#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "problems.hpp"
#include "retreat_coresdk_math/scalar.hpp"
#include "retreat_module_monsters/model.hpp"

namespace retreat::modules_monsters {

namespace {

using Curves = std::vector<std::pair<std::string, std::vector<float>>>;

// The curve of `clip` in `curves` at `seconds` and `fps` (linear between frames, held after the last), empty when the
// clip has no curve.
std::optional<float> sample_curves(const Curves& curves, float fps, const std::string& clip, float seconds) {
    const auto found = std::ranges::find_if(curves, [&](const auto& entry) { return entry.first == clip; });
    if (found == curves.end() || found->second.empty()) {
        return std::nullopt;
    }
    const std::vector<float>& curve = found->second;
    const std::size_t last = curve.size() - 1;
    const float frame = coresdk_math::min_of(coresdk_math::max_of(seconds, 0.0F) * fps, static_cast<float>(last));
    const auto below = static_cast<std::size_t>(std::floor(frame));
    const std::size_t above = std::min(below + 1, last);
    const float blend = frame - static_cast<float>(below);
    return curve[below] + (curve[above] - curve[below]) * blend;
}

// The curves of `clips` mixed by weight; clips without a curve count as 0.
float mixed_curves(const Curves& curves, float fps, const std::vector<MonsterGlowClip>& clips) {
    float total = 0.0F;
    for (const MonsterGlowClip& clip : clips) {
        total += coresdk_math::max_of(clip.weight, 0.0F);
    }
    if (total <= 0.0F) {
        return 0.0F;
    }
    float sum = 0.0F;
    for (const MonsterGlowClip& clip : clips) {
        sum +=
            coresdk_math::max_of(clip.weight, 0.0F) * sample_curves(curves, fps, clip.clip, clip.time).value_or(0.0F);
    }
    return sum / total;
}

}  // namespace

std::optional<MonsterSpecialClipAt> MonsterSpecialClips::at(float seconds) const {
    for (std::size_t index = parts.size(); index > 0; --index) {
        const MonsterSpecialPart& part = parts[index - 1];
        if (part.starts_at <= seconds + 1e-4F) {
            const float time = coresdk_math::max_of(seconds - part.starts_at, 0.0F);
            const bool last = index == parts.size();
            if (last && time >= part.clip.seconds) {
                return std::nullopt;
            }
            return MonsterSpecialClipAt{.clip = &part.clip, .time = coresdk_math::min_of(time, part.clip.seconds)};
        }
    }
    return std::nullopt;
}

float MonsterSpecialClips::seconds() const {
    return parts.empty() ? 0.0F : parts.back().starts_at + parts.back().clip.seconds;
}

std::vector<std::string> MonsterGlow::problems(const std::string& owner) const {
    std::vector<std::string> found;
    if (!is_positive(fps)) {
        found.push_back(owner + ": glow.fps must be more than 0, got " + number_text(fps));
    }
    if (!(std::isfinite(full_factor) && full_factor >= 1.0F)) {
        found.push_back(owner + ": glow.full_factor must be 1 or more, got " + number_text(full_factor));
    }
    if (full_materials.empty() && dark_materials.empty() && own_curves.empty()) {
        found.push_back(owner + ": glow names no material");
    }
    std::vector<std::pair<std::string, const std::vector<float>*>> all;
    std::size_t curve_count = curves.size();
    for (const MonsterMaterialCurves& own : own_curves) {
        curve_count += own.curves.size();
    }
    all.reserve(curve_count);
    for (const auto& [clip, curve] : curves) {
        all.emplace_back(clip, &curve);
    }
    for (const MonsterMaterialCurves& own : own_curves) {
        for (const auto& [clip, curve] : own.curves) {
            all.emplace_back(std::format("{}` of `{}", clip, own.material), &curve);
        }
    }
    for (const auto& [clip, curve] : all) {
        if (curve->empty()) {
            found.push_back(std::format("{}: glow curve of `{}` is empty", owner, clip));
        }
        for (const float value : *curve) {
            if (!(value >= -1.0F && value <= 1.0F)) {
                found.push_back(
                    std::format("{}: glow curve of `{}` has {}, outside -1 to 1", owner, clip, number_text(value)));
                break;
            }
        }
    }
    return found;
}

std::vector<std::pair<std::string, float>> MonsterGlow::own_factors(const std::vector<MonsterGlowClip>& clips) const {
    std::vector<std::pair<std::string, float>> factors_found;
    for (const MonsterMaterialCurves& own : own_curves) {
        const float value = mixed_curves(own.curves, fps, clips);
        factors_found.emplace_back(own.material, factors(value).first);
    }
    return factors_found;
}

std::optional<float> MonsterGlow::sample(const std::string& clip, float seconds) const {
    return sample_curves(curves, fps, clip, seconds);
}

std::pair<float, float> MonsterGlow::factors(float value) const {
    const float clamped = coresdk_math::clamp(value, -1.0F, 1.0F);
    const float full = clamped >= 0.0F ? 1.0F + clamped * (full_factor - 1.0F) : 1.0F + clamped;
    return {full, 1.0F + coresdk_math::min_of(clamped, 0.0F)};
}

float glow_curve_value(const MonsterGlow& glow, const std::vector<MonsterGlowClip>& clips) {
    return mixed_curves(glow.curves, glow.fps, clips);
}

std::vector<std::string> MonsterModel::problems(const std::string& owner) const {
    std::vector<std::string> found;
    std::vector<const MonsterClip*> named{&clips.idle, &clips.walk.clip};
    if (clips.run) {
        named.push_back(&clips.run->clip);
    }
    if (clips.walk_back) {
        named.push_back(&clips.walk_back->clip);
    }
    if (clips.attack) {
        named.push_back(&clips.attack->clip);
    }
    if (clips.hit) {
        named.push_back(&clips.hit->clip);
    }
    if (clips.notice) {
        named.push_back(&*clips.notice);
    }
    if (clips.death) {
        named.push_back(&*clips.death);
    }
    for (const MonsterSpecialClips& special : clips.specials) {
        for (const MonsterSpecialPart& part : special.parts) {
            named.push_back(&part.clip);
        }
        bool ordered = !special.parts.empty() && special.parts.front().starts_at == 0.0F;
        for (std::size_t index = 1; index < special.parts.size(); ++index) {
            ordered = ordered && special.parts[index].starts_at > special.parts[index - 1].starts_at;
        }
        if (!ordered) {
            std::string starts;
            for (const MonsterSpecialPart& part : special.parts) {
                if (!starts.empty()) {
                    starts += ", ";
                }
                starts += number_text(part.starts_at);
            }
            found.push_back(std::format("{}: the special's clips must start at 0 and then later and later, got [{}]",
                                        owner, starts));
        }
        if (!(special.hit_seconds > 0.0F && special.hit_seconds <= special.seconds())) {
            found.push_back(owner + ": the special's hit time " + number_text(special.hit_seconds) +
                            " must be within its clips' " + number_text(special.seconds()) + " s");
        }
    }
    for (const MonsterClip* clip : named) {
        if (!is_positive(clip->seconds)) {
            found.push_back(owner + ": clip `" + clip->name + "` must last more than 0 s, got " +
                            number_text(clip->seconds));
        }
    }
    std::vector<const MonsterGait*> gaits{&clips.walk};
    if (clips.run) {
        gaits.push_back(&*clips.run);
    }
    if (clips.walk_back) {
        gaits.push_back(&*clips.walk_back);
    }
    for (const MonsterGait* gait : gaits) {
        if (gait->speed && !is_positive(*gait->speed)) {
            found.push_back(owner + ": gait `" + gait->clip.name + "` speed must be more than 0");
        }
    }
    if (clips.attack &&
        !(clips.attack->hit_seconds > 0.0F && clips.attack->hit_seconds <= clips.attack->clip.seconds)) {
        found.push_back(owner + ": attack clip `" + clips.attack->clip.name + "` hit time " +
                        number_text(clips.attack->hit_seconds) + " must be within its " +
                        number_text(clips.attack->clip.seconds) + " s");
    }
    if (clips.hit && clips.hit->moving_mask) {
        const std::string& mask = *clips.hit->moving_mask;
        const bool listed = std::ranges::any_of(masks, [&](const auto& item) { return item.name == mask; });
        if (!listed) {
            found.push_back(owner + ": hit mask `" + mask + "` is not in the model's masks");
        }
    }
    if (!(clips.walk_from > 0.0F && clips.walk_from < clips.run_from)) {
        found.push_back(owner + ": walk_from " + number_text(clips.walk_from) +
                        " must be more than 0 and below run_from " + number_text(clips.run_from));
    }
    if (!is_positive(clips.crossfade_seconds)) {
        found.push_back(owner + ": crossfade_seconds must be more than 0");
    }
    if (!(is_positive(scale) && std::isfinite(yaw))) {
        found.push_back(owner + ": model scale must be more than 0, yaw finite");
    }
    if (glow) {
        const auto from_glow = glow->problems(owner);
        found.insert(found.end(), from_glow.begin(), from_glow.end());
    }
    return found;
}

}  // namespace retreat::modules_monsters
