// The stateful half of `layered.rs`: `Action::advance`, `Animator::step` and the clip list.
#include <algorithm>
#include <cmath>
#include <cstddef>

#include "retreat_module_character_visuals/layered.hpp"

namespace retreat::modules_character_visuals {

namespace {

// A wanted clip of a layer.
struct Target {
    std::string clip{};
    float weight = 1.0F;
    float rate = 1.0F;
    bool in_phase = false;
    // One-shots: the time to show (the action's own clock).
    std::optional<float> action_time{};
};

[[nodiscard]] Target looped(const std::string& clip) {
    return {.clip = clip};
}

[[nodiscard]] Target action_target(const Action& action) {
    return {.clip = action.clip, .rate = action.rate, .action_time = action.time};
}

[[nodiscard]] float wrap(float value, float length) {
    const float rest = std::fmod(value, length);
    return rest < 0.0F ? rest + length : rest;
}

// Moves a layer's clips toward `targets`: weights by `fade` (of the whole way) per call, times by their own rate (gait
// clips from the shared phase, actions from their clock). A clip that reached weight 0 and is not wanted leaves. With
// `never_empty`, a target that would start alone (nothing else showing) starts at full weight.
void fade_layer(std::vector<LayerClip>& entries, const std::vector<Target>& targets, float fade, float dt, float phase,
                const LayeredAnimations& animations, bool never_empty) {
    float showing = 0.0F;
    for (const LayerClip& entry : entries) {
        showing += entry.weight;
    }
    for (const Target& target : targets) {
        if (std::ranges::find(entries, target.clip, &LayerClip::clip) == entries.end()) {
            const bool start_full = never_empty && showing <= 0.0F;
            entries.push_back({.clip = target.clip,
                               .weight = start_full ? target.weight : 0.0F,
                               .time = 0.0F,
                               .looping = animations.looping(target.clip),
                               .rate = target.rate,
                               .in_phase = target.in_phase});
        }
    }
    for (LayerClip& entry : entries) {
        const auto wanted = std::ranges::find(targets, entry.clip, &Target::clip);
        const float goal = wanted == targets.end() ? 0.0F : wanted->weight;
        entry.weight = entry.weight < goal ? std::min(entry.weight + fade, goal) : std::max(entry.weight - fade, goal);
        if (wanted != targets.end()) {
            entry.rate = wanted->rate;
            entry.in_phase = wanted->in_phase;
            if (wanted->action_time) {
                entry.time = *wanted->action_time;
                continue;
            }
        }
        const float duration = animations.duration(entry.clip);
        if (entry.in_phase) {
            entry.time = phase * duration;
        } else if (entry.looping) {
            entry.time = wrap(entry.time + (dt * entry.rate), duration);
        } else {
            entry.time = std::min(entry.time + (dt * entry.rate), duration);
        }
    }
    std::erase_if(entries, [&](const LayerClip& entry) {
        return !(entry.weight > 0.0F) && std::ranges::find(targets, entry.clip, &Target::clip) == targets.end();
    });
}

// A dodge, a jump start or a landing, decided from what changed since `before`.
void start_body_actions(Animator& animator, const LayeredAnimations& animations, const AnimatorInput& input,
                        const Seen& before, float speed) {
    if (input.shown.dodges != before.dodges) {
        animator.base_action = Action::once(dodge_clip(animations, input.shown.dodge_direction), 1.0F);
    } else if (before.grounded && !input.grounded && input.velocity.y > 1.0F) {
        animator.base_action = Action::once(animations.jump_start, 1.0F);
    } else if (!before.grounded && input.grounded && before.airborne_seconds > 0.25F && speed < animations.jog_from &&
               !animator.base_action) {
        animator.base_action = Action::once(animations.jump_land, 1.0F);
    }
}

// An attack or an ability, on the upper body.
void start_upper_actions(Animator& animator, const LayeredAnimations& animations, const AnimatorInput& input,
                         const Seen& before) {
    const gameplay_api::ShownActions& shown = input.shown;
    if (shown.attacks != before.attacks) {
        const std::string_view clip = animations.weapon(shown.attack_style).attack(shown.attack_step);
        const ClipInfo* info = animations.clip(clip);
        std::optional<Action> combo;
        if (info != nullptr) {
            combo = combo_attack_action(*info, static_cast<float>(shown.attack_windup_millis) / 1000.0F,
                                        static_cast<float>(shown.attack_recover_millis) / 1000.0F);
        }
        if (!combo) {
            const float seconds = static_cast<float>(shown.attack_millis) / 1000.0F;
            const float rate = seconds > 0.0F ? std::clamp(animations.duration(clip) / seconds, 0.25F, 4.0F) : 1.0F;
            combo = Action::once(clip, rate);
        }
        animator.upper_action = combo;
        if (!shown.attack_style) {
            animator.fists_up = animations.bare_hands_guard_seconds;
        }
    } else if (shown.abilities != before.abilities) {
        const std::string& clip = shown.ability == gameplay_api::AbilityLook::Buff ? animations.buff : animations.cast;
        animator.upper_action = Action::once(clip, 1.0F);
    }
}

// What rose since the last frame.
void start_actions(Animator& animator, const LayeredAnimations& animations, const AnimatorInput& input,
                   const Seen& before, float speed, bool alive) {
    if (!alive) {
        if (!animator.base_action || animator.base_action->clip != animations.death) {
            animator.base_action = Action::once(animations.death, 1.0F);
            animator.base_action->hold = true;
        }
        animator.upper_action.reset();
        return;
    }
    if (animator.base_action && animator.base_action->hold) {
        animator.base_action.reset();  // alive again (a respawn)
    }
    // Damage wins over everything seen in the same frame, and the hit reaction cancels every other clip: a dodge, jump
    // or landing on the base and an attack, cast or buff on the upper body (the user's rule, 2026-12-09; the game holds
    // the character still and starts nothing meanwhile, contract `HitStun`).
    const bool hurt = before.health && input.health && *input.health < *before.health;
    const bool reacting = animator.upper_action && animator.upper_action->clip == animations.hit;
    if (hurt) {
        if (!input.shown.main_hand) {
            animator.fists_up = animations.bare_hands_guard_seconds;
        }
        animator.base_action.reset();
        animator.upper_action = Action::once(animations.hit, 1.0F);
    } else if (!reacting) {  // nothing new starts over a running hit reaction
        start_body_actions(animator, animations, input, before, speed);
        start_upper_actions(animator, animations, input, before);
    }
}

[[nodiscard]] std::vector<Target> base_targets(const Animator& animator, const LayeredAnimations& animations,
                                               const AnimatorInput& input, const std::optional<GaitChoice>& gait) {
    if (animator.base_action) {
        return {action_target(*animator.base_action)};
    }
    if (!input.grounded) {
        return {looped(animations.jump_air)};
    }
    if (!gait) {
        return {looped(animations.idle)};
    }
    std::vector<Target> targets;
    for (const auto& [clip, weight] : gait->clips) {
        targets.push_back({.clip = clip, .weight = weight, .rate = gait->rate, .in_phase = true});
    }
    return targets;
}

[[nodiscard]] std::vector<Target> arms_targets(const Animator& animator, const LayeredAnimations& animations,
                                               const AnimatorInput& input, bool alive) {
    const FourWays& dodge = animations.dodge;
    const bool dodging_or_dead =
        animator.base_action && (animator.base_action->hold || animator.base_action->clip == dodge.forward ||
                                 animator.base_action->clip == dodge.back || animator.base_action->clip == dodge.left ||
                                 animator.base_action->clip == dodge.right);
    if (!alive || dodging_or_dead) {
        return {};
    }
    const auto style = input.shown.main_hand;
    if (!style && animator.fists_up <= 0.0F) {
        return {};
    }
    return {looped(animations.weapon(style).stance)};
}

[[nodiscard]] std::vector<Target> upper_targets(const Animator& animator, const LayeredAnimations& animations,
                                                bool alive) {
    if (!alive) {
        return {};
    }
    if (animator.upper_action) {
        return {action_target(*animator.upper_action)};
    }
    if (!animator.guard_time) {
        return {};
    }
    if (*animator.guard_time < animations.duration(animations.block_raise)) {
        return {{.clip = animations.block_raise, .action_time = animator.guard_time}};
    }
    return {looped(animations.block_hold)};
}

}  // namespace

Action Action::once(std::string_view clip, float rate) {
    return {.clip = std::string(clip), .rate = rate};
}

void Action::advance(float dt) {
    float left = dt;
    if (split && time < split->hit_time) {
        const float to_hit = (split->hit_time - time) / std::max(rate, 1e-6F);
        if (left <= to_hit) {
            time += left * rate;
            return;
        }
        time = split->hit_time;
        left -= to_hit;
        rate = split->after_rate;
        split.reset();
    }
    time += left * rate;
}

void Animator::step(const LayeredAnimations& animations, const AnimatorInput& input, float dt) {
    const float step_seconds = frozen ? 0.0F : std::max(dt, 0.0F);
    const bool alive = !input.health || *input.health > 0;
    const Seen before = seen.value_or(Seen{.attacks = input.shown.attacks,
                                           .abilities = input.shown.abilities,
                                           .dodges = input.shown.dodges,
                                           .health = input.health,
                                           .grounded = input.grounded});
    const float speed = std::sqrt((input.velocity.x * input.velocity.x) + (input.velocity.z * input.velocity.z));
    const coresdk_math::Vec2 relative = relative_ground_velocity(input.velocity, input.facing);

    // Actions already running move on; finished ones end.
    for (std::optional<Action>* action : {&base_action, &upper_action}) {
        if (*action) {
            (*action)->advance(step_seconds);
            if (!(*action)->hold && (*action)->time >= animations.duration((*action)->clip)) {
                action->reset();
            }
        }
    }
    fists_up = std::max(fists_up - step_seconds, 0.0F);

    start_actions(*this, animations, input, before, speed, alive);

    // Guard: raise, then hold.
    if (alive && input.guard_raised) {
        guard_time = guard_time ? *guard_time + step_seconds : 0.0F;
    } else {
        guard_time.reset();
    }

    // The locomotion phase advances with the gait the character is in.
    const std::optional<GaitChoice> gait = gait_for(animations, speed, relative);
    if (gait) {
        phase = wrap(phase + (step_seconds * gait->rate / gait->cycle), 1.0F);
    }

    const std::array<std::vector<Target>, 3> targets{base_targets(*this, animations, input, gait),
                                                     arms_targets(*this, animations, input, alive),
                                                     upper_targets(*this, animations, alive)};
    const float fade = step_seconds / animations.crossfade_seconds;
    const bool first_frame = !seen.has_value();
    for (std::size_t layer = 0; layer < layers.size(); ++layer) {
        // The base always shows something: a new clip with nothing else starts in full.
        fade_layer(layers.at(layer), targets.at(layer), first_frame ? 1.0F : fade, step_seconds, phase, animations,
                   layer == 0);
    }

    seen = Seen{.attacks = input.shown.attacks,
                .abilities = input.shown.abilities,
                .dodges = input.shown.dodges,
                .health = input.health,
                .grounded = input.grounded,
                .airborne_seconds = input.grounded ? 0.0F : before.airborne_seconds + step_seconds};
}

std::vector<engine_api::ClipPlayback> Animator::playback(const LayeredAnimations& animations) const {
    if (posed) {
        engine_api::ClipPlayback shown = engine_api::ClipPlayback::once(posed->first);
        shown.time = posed->second;
        return {shown};
    }
    std::vector<engine_api::ClipPlayback> clips;
    for (const AnimationLayer layer : animation_layers) {
        std::optional<std::string> mask;
        if (layer == AnimationLayer::Arms) {
            mask = animations.arms_mask;
        } else if (layer == AnimationLayer::Upper) {
            mask = animations.upper_mask;
        }
        for (const LayerClip& entry : layers.at(static_cast<std::size_t>(layer))) {
            if (entry.weight <= 0.0F ||
                std::ranges::find(clips, entry.clip, &engine_api::ClipPlayback::clip) != clips.end()) {
                continue;
            }
            clips.push_back({.clip = entry.clip,
                             .weight = std::clamp(entry.weight, 0.0F, 1.0F),
                             .speed = 1.0F,
                             .looping = entry.looping,
                             .mask = mask,
                             .time = entry.time});
        }
    }
    return clips;
}

std::vector<const LayerClip*> Animator::playing(AnimationLayer layer) const {
    std::vector<const LayerClip*> shown;
    for (const LayerClip& entry : layers.at(static_cast<std::size_t>(layer))) {
        if (entry.weight > 0.0F) {
            shown.push_back(&entry);
        }
    }
    return shown;
}

}  // namespace retreat::modules_character_visuals
