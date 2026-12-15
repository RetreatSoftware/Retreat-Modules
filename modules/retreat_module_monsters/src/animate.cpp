// The pure animation rules of a monster (port of `animate.rs` without its system, which is animate_system.cpp).
#include "retreat_module_monsters/animate.hpp"

#include <algorithm>
#include <cmath>

#include "retreat_coresdk_math/scalar.hpp"

namespace retreat::modules_monsters {

namespace {

namespace math = coresdk_math;

// Rust's `f32::rem_euclid`: the remainder of `value / length`, never negative. Not the libm remainder (libm is banned in
// simulation code); clip phases are small, so the floor of the quotient is exact.
float rem_euclid(float value, float length) {
    const float quotient = static_cast<float>(math::to_i32_floor(value / length));
    const float rest = value - quotient * length;
    return rest < 0.0F ? rest + math::abs_of(length) : rest;
}

// The length of the clip called `name` among the model's clips (1 s when it has none of that name).
float clip_seconds(const MonsterClips& clips, const std::string& name) {
    std::vector<const MonsterClip*> all{&clips.idle, &clips.walk.clip};
    if (clips.run) {
        all.push_back(&clips.run->clip);
    }
    if (clips.walk_back) {
        all.push_back(&clips.walk_back->clip);
    }
    if (clips.attack) {
        all.push_back(&clips.attack->clip);
    }
    if (clips.hit) {
        all.push_back(&clips.hit->clip);
    }
    if (clips.notice) {
        all.push_back(&*clips.notice);
    }
    if (clips.death) {
        all.push_back(&*clips.death);
    }
    for (const MonsterSpecialClips& special : clips.specials) {
        for (const MonsterSpecialPart& part : special.parts) {
            all.push_back(&part.clip);
        }
    }
    for (const MonsterClip* clip : all) {
        if (clip->name == name) {
            return clip->seconds;
        }
    }
    return 1.0F;
}

bool is_looping(const MonsterClips& clips, const std::string& name) {
    return name == clips.idle.name || name == clips.walk.clip.name || (clips.run && clips.run->clip.name == name) ||
           (clips.walk_back && clips.walk_back->clip.name == name);
}

MonsterAction one_shot(const MonsterClip& clip, float rate, bool hold) {
    return {.clip = clip.name, .time = 0.0F, .rate = rate, .hold = hold};
}

// The clip special `index`'s sequence shows `seconds` after its start, as a whole-body action (empty once over).
std::optional<MonsterAction> special_action(const MonsterClips& clips, std::size_t index, float seconds) {
    if (index >= clips.specials.size()) {
        return std::nullopt;
    }
    const auto showing = clips.specials[index].at(seconds);
    if (!showing) {
        return std::nullopt;
    }
    return MonsterAction{.clip = showing->clip->name, .time = showing->time, .rate = 1.0F, .hold = false};
}

// Whether the sequence of special `index` at `seconds` is before its hit (Windup) or at and after it (Recovery).
AttackPhase special_phase(const MonsterClips& clips, std::size_t index, float seconds) {
    const float hit = index < clips.specials.size() ? clips.specials[index].hit_seconds : 0.0F;
    return seconds + 1e-4F < hit ? AttackPhase::Windup : AttackPhase::Recovery;
}

const MonsterTarget* target_named(const std::vector<MonsterTarget>& targets, const std::string& clip) {
    const auto found = std::ranges::find(targets, clip, &MonsterTarget::clip);
    return found == targets.end() ? nullptr : &*found;
}

// Moves a layer's clips toward `targets` by `fade` of the whole way, times by their own rate (gait clips from the
// shared phase, actions from their clock). With `never_empty`, a target that would start alone starts at full weight.
void fade_layer(std::vector<MonsterLayerClip>& entries, const std::vector<MonsterTarget>& targets, float fade, float dt,
                float phase, const MonsterClips& clips, bool never_empty) {
    float showing = 0.0F;
    for (const MonsterLayerClip& entry : entries) {
        showing += entry.weight;
    }
    for (const MonsterTarget& target : targets) {
        if (std::ranges::find(entries, target.clip, &MonsterLayerClip::clip) == entries.end()) {
            const bool start_full = never_empty && showing <= 0.0F;
            entries.push_back({.clip = target.clip,
                               .weight = start_full ? target.weight : 0.0F,
                               .time = 0.0F,
                               .looping = is_looping(clips, target.clip),
                               .rate = target.rate,
                               .in_phase = target.in_phase});
        }
    }
    for (MonsterLayerClip& entry : entries) {
        const MonsterTarget* wanted = target_named(targets, entry.clip);
        const float goal = wanted != nullptr ? wanted->weight : 0.0F;
        if (entry.weight < goal) {
            entry.weight = math::min_of(entry.weight + fade, goal);
        } else {
            entry.weight = math::max_of(entry.weight - fade, goal);
        }
        if (wanted != nullptr) {
            entry.rate = wanted->rate;
            entry.in_phase = wanted->in_phase;
            if (wanted->action_time) {
                entry.time = *wanted->action_time;
                continue;
            }
        }
        const float seconds = clip_seconds(clips, entry.clip);
        if (entry.in_phase) {
            entry.time = phase * seconds;
        } else if (entry.looping) {
            entry.time = rem_euclid(entry.time + dt * entry.rate, seconds);
        } else {
            entry.time = math::min_of(entry.time + dt * entry.rate, seconds);
        }
    }
    std::erase_if(entries, [&](const MonsterLayerClip& entry) {
        return entry.weight <= 0.0F && target_named(targets, entry.clip) == nullptr;
    });
}

MonsterTarget action_target(const MonsterAction& action) {
    return {.clip = action.clip, .weight = 1.0F, .rate = action.rate, .in_phase = false, .action_time = action.time};
}

}  // namespace

std::string_view layer_word(MonsterLayer layer) {
    return layer == MonsterLayer::Base ? "base" : "head";
}

std::optional<MonsterLayer> layer_from_word(std::string_view word) {
    if (word == "base") {
        return MonsterLayer::Base;
    }
    if (word == "head") {
        return MonsterLayer::Head;
    }
    return std::nullopt;
}

std::optional<MonsterGaitChoice> gait_for(const MonsterClips& clips, float speed, Mode mode) {
    if (speed < clips.walk_from) {
        return std::nullopt;
    }
    const MonsterGait* gait = &clips.walk;
    if (clips.walk_back && mode == Mode::Back) {
        gait = &*clips.walk_back;
    } else if (clips.run && speed >= clips.run_from) {
        gait = &*clips.run;
    }
    const float rate = gait->speed ? speed / *gait->speed : 1.0F;
    return MonsterGaitChoice{
        .clip = gait->clip.name, .rate = math::clamp(rate, 0.25F, 4.0F), .cycle = gait->clip.seconds};
}

float attack_rate(float hit_seconds, float windup_seconds) {
    if (windup_seconds > 0.0F) {
        return math::clamp(hit_seconds / windup_seconds, 0.25F, 4.0F);
    }
    return 1.0F;
}

std::optional<AttackPhase> attack_phase(const MonsterClips& clips, const std::optional<MonsterAction>& action) {
    if (!clips.attack || !action || action->clip != clips.attack->clip.name) {
        return std::nullopt;
    }
    // Times are summed tick by tick: allow float error at the hit tick.
    return action->time + 1e-4F < clips.attack->hit_seconds ? AttackPhase::Windup : AttackPhase::Recovery;
}

std::optional<float> attack_phase_progress(const MonsterClips& clips, const MonsterAnimator& animator) {
    if (!clips.attack || !animator.action || animator.action->clip != clips.attack->clip.name) {
        return std::nullopt;
    }
    return math::clamp(animator.action->time / clips.attack->hit_seconds, 0.0F, 1.0F);
}

void MonsterAnimator::step(const MonsterClips& clips, const MonsterAnimInput& input, float frame_dt) {
    const float dt = frozen ? 0.0F : math::max_of(frame_dt, 0.0F);
    const bool alive = !input.health || *input.health > 0;
    const auto [seen_mode, seen_health] = seen.value_or(std::pair{input.mode, input.health});
    const bool moving = input.speed >= clips.walk_from;
    const std::string* attack_clip = clips.attack ? &clips.attack->clip.name : nullptr;
    const MonsterClip* head_flinch = clips.hit && clips.hit->moving_mask ? &clips.hit->clip : nullptr;

    // Running actions move on; finished ones end.
    for (std::optional<MonsterAction>* slot : {&action, &head_action}) {
        if (*slot) {
            MonsterAction& running = **slot;
            const float seconds = clip_seconds(clips, running.clip);
            running.time += dt * running.rate;
            if (running.hold) {
                running.time = math::min_of(running.time, seconds);
            } else if (running.time >= seconds) {
                slot->reset();
            }
        }
    }

    // A special's sequence moves on and picks the clip it shows; it ends with its last clip.
    if (special_seconds) {
        *special_seconds += dt;
        std::optional<MonsterAction> showing = special_action(clips, special_index, *special_seconds);
        if (!showing) {
            special_seconds.reset();
        }
        action = std::move(showing);
    }

    if (!alive) {
        special_seconds.reset();
        if (clips.death && (!action || action->clip != clips.death->name)) {
            action = one_shot(*clips.death, 1.0F, true);
        }
        head_action.reset();
        flinch_waiting = false;
    } else {
        if (action && action->hold) {
            action.reset();
        }
        const bool mode_changed = seen.has_value() && seen_mode != input.mode;
        const bool hurt = seen_health && input.health && *input.health < *seen_health;
        std::optional<AttackPhase> special_phase_now;
        if (special_seconds) {
            special_phase_now = special_phase(clips, special_index, *special_seconds);
        }
        if (mode_changed && input.mode == Mode::Special && input.special < clips.specials.size()) {
            special_index = input.special;
            special_seconds = 0.0F;
            action = special_action(clips, special_index, 0.0F);
            head_action.reset();
            flinch_waiting = hurt && head_flinch != nullptr;
        } else if (mode_changed && input.mode == Mode::Windup && clips.attack) {
            special_seconds.reset();
            const float rate = attack_rate(clips.attack->hit_seconds, input.windup_seconds);
            action = one_shot(clips.attack->clip, rate, false);
            head_action.reset();
            // Hit in the very tick the wind-up starts: the flinch waits like any other.
            flinch_waiting = hurt && head_flinch != nullptr;
        } else if (mode_changed && input.mode == Mode::Notice && clips.notice) {
            const float rate = input.notice_seconds > 0.0F
                                   ? math::clamp(clips.notice->seconds / input.notice_seconds, 0.25F, 4.0F)
                                   : 1.0F;
            action = one_shot(*clips.notice, rate, false);
        } else if (hurt && clips.hit) {
            const std::optional<AttackPhase> phase_then =
                special_phase_now ? special_phase_now : attack_phase(clips, action);
            if (phase_then == AttackPhase::Windup) {
                // The attack is never cut: during the wind-up the flinch waits for the hit time; during the recovery it
                // plays on the head over the attack.
                flinch_waiting = head_flinch != nullptr;
            } else if (phase_then == AttackPhase::Recovery) {
                if (head_flinch != nullptr) {
                    head_action = one_shot(*head_flinch, 1.0F, false);
                }
            } else if (!moving) {
                action = one_shot(clips.hit->clip, 1.0F, false);
            } else if (clips.hit->moving_mask) {
                head_action = one_shot(clips.hit->clip, 1.0F, false);
            }
        }
        // A flinch that waited through the wind-up plays once the attack passes its hit time (or at once if the attack
        // ended some other way).
        const std::optional<AttackPhase> phase_now =
            special_seconds ? std::optional(special_phase(clips, special_index, *special_seconds))
                            : attack_phase(clips, action);
        if (flinch_waiting && phase_now != AttackPhase::Windup) {
            flinch_waiting = false;
            if (head_flinch != nullptr) {
                head_action = one_shot(*head_flinch, 1.0F, false);
            }
        }
        // Moving ends a whole-body notice or flinch: the gait takes over, no sliding. Moving after the special's
        // recovery ends its sequence (no sliding).
        if (moving && input.mode != Mode::Special && input.mode != Mode::SpecialRecover) {
            special_seconds.reset();
        }
        if (moving && !special_seconds && action && (attack_clip == nullptr || action->clip != *attack_clip)) {
            action.reset();
        }
    }

    const std::optional<MonsterGaitChoice> gait = gait_for(clips, input.speed, input.mode);
    if (gait) {
        phase = rem_euclid(phase + dt * gait->rate / gait->cycle, 1.0F);
    }
    const std::array<std::vector<MonsterTarget>, 2> wanted = targets(clips, gait);
    const float fade = seen.has_value() ? dt / clips.crossfade_seconds : 1.0F;
    for (std::size_t layer = 0; layer < wanted.size(); ++layer) {
        fade_layer(layers.at(layer), wanted.at(layer), fade, dt, phase, clips, layer == 0);
    }
    seen = std::pair{input.mode, input.health};
}

std::array<std::vector<MonsterTarget>, 2> MonsterAnimator::targets(const MonsterClips& clips,
                                                                   const std::optional<MonsterGaitChoice>& gait) const {
    std::vector<MonsterTarget> base;
    if (action) {
        base.push_back(action_target(*action));
    } else if (gait) {
        base.push_back(
            {.clip = gait->clip, .weight = 1.0F, .rate = gait->rate, .in_phase = true, .action_time = std::nullopt});
    } else {
        base.push_back(
            {.clip = clips.idle.name, .weight = 1.0F, .rate = 1.0F, .in_phase = false, .action_time = std::nullopt});
    }
    std::vector<MonsterTarget> head;
    if (head_action) {
        head.push_back(action_target(*head_action));
    }
    return {std::move(base), std::move(head)};
}

std::vector<engine_api::ClipPlayback> MonsterAnimator::playback(const MonsterClips& clips) const {
    if (posed) {
        engine_api::ClipPlayback shown = engine_api::ClipPlayback::once(posed->first);
        shown.time = posed->second;
        return {shown};
    }
    const std::optional<std::string> head_mask = clips.hit ? clips.hit->moving_mask : std::nullopt;
    std::vector<engine_api::ClipPlayback> list;
    for (std::size_t layer = 0; layer < layers.size(); ++layer) {
        const std::optional<std::string> mask = layer == 0 ? std::nullopt : head_mask;
        if (layer == 1 && !mask) {
            continue;
        }
        for (const MonsterLayerClip& entry : layers.at(layer)) {
            if (entry.weight <= 0.0F ||
                std::ranges::find(list, entry.clip, &engine_api::ClipPlayback::clip) != list.end()) {
                continue;
            }
            list.push_back({.clip = entry.clip,
                            .weight = math::clamp(entry.weight, 0.0F, 1.0F),
                            .speed = 1.0F,
                            .looping = entry.looping,
                            .mask = mask,
                            .time = entry.time});
        }
    }
    return list;
}

std::vector<const MonsterLayerClip*> MonsterAnimator::playing(MonsterLayer layer) const {
    std::vector<const MonsterLayerClip*> shown;
    for (const MonsterLayerClip& entry : layers.at(layer == MonsterLayer::Base ? 0 : 1)) {
        if (entry.weight > 0.0F) {
            shown.push_back(&entry);
        }
    }
    return shown;
}

const MonsterLayerClip* MonsterAnimator::strongest(MonsterLayer layer) const {
    // Rust's `max_by` keeps the last of equal maxima.
    const MonsterLayerClip* best = nullptr;
    for (const MonsterLayerClip* entry : playing(layer)) {
        if (best == nullptr || entry->weight >= best->weight) {
            best = entry;
        }
    }
    return best;
}

}  // namespace retreat::modules_monsters
