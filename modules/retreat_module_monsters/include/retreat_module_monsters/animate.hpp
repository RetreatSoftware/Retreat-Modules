// How a monster's model is animated (port of `animate.rs`): which clips play, on which layer, at which time, rate and
// weight. Pure rules (MonsterAnimator::step, gait_for) fed each frame from shared state by the render-only system
// `animate_monsters`, so every machine (server, the attacker's client, every other client) shows the same.
//
// Rules (`docs/modules/monsters.md` lists them in words):
// - Base layer (whole body): idle standing; walk or run by ground speed (rate = ground speed / the clip's authored
//   speed, the two gaits in one phase so a change keeps the feet in step); a one-shot action replaces them: the attack
//   from the start of the wind-up (rate = the clip's hit time / the wind-up's seconds, so the hit lands exactly at the
//   end of the wind-up, when the server applies the damage), notice while noticing, a hit flinch standing, death
//   (held).
// - Head layer (the hit clip's mask): the flinch over walk or run, and over the attack's recovery (after its hit time;
//   the attack keeps playing underneath, never cut).
// - A hit during the wind-up shows no flinch then (the telegraph stays clean): it waits and plays on the head the
//   moment the attack passes its hit time (MonsterAnimator::flinch_waiting).
// - Moving ends a whole-body notice or flinch (no sliding).
// - Every change crossfades over the model's crossfade_seconds.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retreat_engine_api/animation_playback.hpp"
#include "retreat_module_monsters/mode.hpp"
#include "retreat_module_monsters/model.hpp"

namespace retreat::modules_monsters {

// The two layers, bottom first.
enum class MonsterLayer : std::uint8_t {
    // The whole body.
    Base,
    // The hit clip's mask (head and neck) over the base.
    Head,
};

// The word scripts use.
[[nodiscard]] std::string_view layer_word(MonsterLayer layer);
[[nodiscard]] std::optional<MonsterLayer> layer_from_word(std::string_view word);

// What a machine knows about a monster this frame (all from shared state and its kind's data).
struct MonsterAnimInput {
    // Ground speed, m/s.
    float speed = 0.0F;
    Mode mode = Mode::Idle;
    std::optional<std::uint32_t> health{};
    // Its kind's wind-up (the attack clip's hit time lands at its end).
    float windup_seconds = 0.0F;
    // Its kind's notice time (the notice clip fills it).
    float notice_seconds = 0.0F;
    // Which of its kind's specials runs or ran last (Monster::special).
    std::uint32_t special = 0;
};

// One clip of a layer with its weight and own time.
struct MonsterLayerClip {
    std::string clip;
    float weight = 0.0F;
    // Seconds into the clip.
    float time = 0.0F;
    bool looping = false;
    // Playback rate this frame (time advances by dt * rate).
    float rate = 1.0F;
    // A gait clip: its time is the shared phase times its length.
    bool in_phase = false;

    [[nodiscard]] bool operator==(const MonsterLayerClip&) const = default;
};

// A one-shot started by an event.
struct MonsterAction {
    std::string clip;
    // Seconds into the clip (already scaled by rate).
    float time = 0.0F;
    float rate = 1.0F;
    // Hold the last frame instead of ending (death).
    bool hold = false;

    [[nodiscard]] bool operator==(const MonsterAction&) const = default;
};

// A wanted clip of a layer.
struct MonsterTarget {
    std::string clip;
    float weight = 1.0F;
    float rate = 1.0F;
    bool in_phase = false;
    // One-shots: the time to show (the action's own clock).
    std::optional<float> action_time{};

    [[nodiscard]] bool operator==(const MonsterTarget&) const = default;
};

// The locomotion a ground speed calls for.
struct MonsterGaitChoice {
    std::string clip;
    // Ground speed / the clip's authored speed (1 without one), within 0.25 to 4.
    float rate = 1.0F;
    // Seconds of one cycle of the clip at rate 1.
    float cycle = 0.0F;

    [[nodiscard]] bool operator==(const MonsterGaitChoice&) const = default;
};

// Which locomotion clip plays at `speed` (m/s) while the monster is in `mode`, or empty standing. Backing away (a
// ranged kind's Mode::Back) plays its own walk_back clip, whose authored speed is a positive number like the others.
// Pure.
[[nodiscard]] std::optional<MonsterGaitChoice> gait_for(const MonsterClips& clips, float speed, Mode mode);

// The attack clip's rate so its hit time lands at the end of a wind-up of `windup_seconds`. Pure.
[[nodiscard]] float attack_rate(float hit_seconds, float windup_seconds);

// Where a playing attack clip is: before its hit time (the wind-up) or after (the recovery).
enum class AttackPhase : std::uint8_t { Windup, Recovery };

// Which phase the attack in `action` is in, or empty when the action is not the attack. The hit tick itself counts as
// recovery (the damage lands then). Pure.
[[nodiscard]] std::optional<AttackPhase> attack_phase(const MonsterClips& clips,
                                                      const std::optional<MonsterAction>& action);

struct MonsterAnimator;

// How far the playing attack clip is towards its hit time, 0 to 1 (empty: the attack does not play). The ground
// telegraph grows by it. Pure.
[[nodiscard]] std::optional<float> attack_phase_progress(const MonsterClips& clips, const MonsterAnimator& animator);

// A monster's animation state on this machine (render only, never shared). A local component.
struct MonsterAnimator {
    // Shared locomotion phase, 0 to 1.
    float phase = 0.0F;
    // Base clips, then head clips.
    std::array<std::vector<MonsterLayerClip>, 2> layers{};
    // A whole-body one-shot (attack, notice, hit standing, death).
    std::optional<MonsterAction> action{};
    // A head-masked one-shot (hit while moving, or during the attack's recovery).
    std::optional<MonsterAction> head_action{};
    // Hit during the wind-up: the flinch plays on the head once the attack passes its hit time.
    bool flinch_waiting = false;
    // What was seen last frame (mode and health), to notice a change.
    std::optional<std::pair<Mode, std::optional<std::uint32_t>>> seen{};
    // The clock stopped (`monsters.freeze`): the pose holds.
    bool frozen = false;
    // One clip alone on the whole body at a fixed time (`monsters.pose`), for close-ups.
    std::optional<std::pair<std::string, float>> posed{};
    // Seconds since the special began (its clips play one after the other on the whole body from it), empty when no
    // special plays.
    std::optional<float> special_seconds{};
    // Which special's sequence special_seconds counts (an index into MonsterClips::specials).
    std::size_t special_index = 0;

    // Advances by `dt` seconds with what is known about the monster now. Pure.
    void step(const MonsterClips& clips, const MonsterAnimInput& input, float dt);
    // The clips each layer wants now (base, head). Pure.
    [[nodiscard]] std::array<std::vector<MonsterTarget>, 2> targets(const MonsterClips& clips,
                                                                    const std::optional<MonsterGaitChoice>& gait) const;
    // The engine's clip list: base clips on the whole body, head clips on the hit's mask. A clip wanted on both plays
    // on the base only (the engine lists a clip once).
    [[nodiscard]] std::vector<engine_api::ClipPlayback> playback(const MonsterClips& clips) const;
    // The clips of a layer with weight above zero (pointers into this animator).
    [[nodiscard]] std::vector<const MonsterLayerClip*> playing(MonsterLayer layer) const;
    // The strongest clip of a layer (the last of equally strong ones), nullptr when it plays nothing.
    [[nodiscard]] const MonsterLayerClip* strongest(MonsterLayer layer) const;

    [[nodiscard]] bool operator==(const MonsterAnimator&) const = default;
};

}  // namespace retreat::modules_monsters
