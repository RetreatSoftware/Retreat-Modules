// A skinned character with layered animations: which clips play, on which layer, at which time and weight. Pure rules,
// no systems: `Animator::step` takes what a machine knows about a character this frame and `Animator::playback` gives
// the engine's clip list.
//
// Layers (bone masks named in `LayeredAnimations`): the BASE (whole body: idle, locomotion, jumps, dodges, death),
// ARMS (a weapon stance held over any base) and UPPER (spine and above: attacks, block, cast, buff, hit flinch, over
// any base). Each layer crossfades its clips over `crossfade_seconds`. Locomotion clips are in phase: one shared
// phase, so a walk fading into a run keeps the feet in step.
#pragma once

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retreat_coresdk_math/vec2.hpp"
#include "retreat_coresdk_math/vec3.hpp"
#include "retreat_engine_api/animation_playback.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/shown_actions.hpp"

namespace retreat::modules_character_visuals {

/// One clip of the animation file and the numbers the rules need.
struct ClipInfo {
    std::string name{};
    float duration = 0.0F;
    bool looping = false;
    /// Locomotion: the ground speed (m/s) the clip was made for; 0 for others.
    float speed = 0.0F;
    /// Attacks: seconds into the clip where the hit lands; 0 for others.
    float hit_time = 0.0F;

    [[nodiscard]] bool operator==(const ClipInfo&) const = default;
};

/// A gait's four directions (clip names) and the speed they were made for.
struct DirectionalGait {
    std::string forward{};
    std::string back{};
    std::string left{};
    std::string right{};
    float speed = 0.0F;

    [[nodiscard]] bool operator==(const DirectionalGait&) const = default;
};

/// Four clips, one per direction relative to the facing.
struct FourWays {
    std::string forward{};
    std::string back{};
    std::string left{};
    std::string right{};

    [[nodiscard]] bool operator==(const FourWays&) const = default;
};

/// The stance held on the arms and the attack of each combo step (the opening attack first; a ranged weapon has one).
struct WeaponClips {
    std::string stance{};
    std::vector<std::string> attacks{};

    /// The attack of combo step `step` (0 first); past the list, the steps wrap around. Empty without attacks.
    /// Points into `attacks`.
    [[nodiscard]] std::string_view attack(std::uint32_t step) const;

    [[nodiscard]] bool operator==(const WeaponClips&) const = default;
};

/// Every clip name and number of a layered character. A game builds it from its animation file's description;
/// `validate` checks every named clip exists.
struct LayeredAnimations {
    /// The glTF file with the clips (separate from the body).
    std::string clips_file{};
    std::vector<ClipInfo> clips{};
    /// The bone masks, bottom layer first (the engine's layers).
    std::vector<engine_api::BoneMask> masks{};
    /// The mask of a weapon stance held while moving.
    std::string arms_mask{};
    /// The mask of attacks, block, cast, buff and hit over locomotion.
    std::string upper_mask{};
    std::string idle{};
    /// The slow walk (forward only) and its speed.
    std::string walk{};
    float walk_speed = 0.0F;
    DirectionalGait jog{};
    DirectionalGait run{};
    /// Forward only.
    std::string sprint{};
    float sprint_speed = 0.0F;
    /// Ground speeds where the gaits change (m/s): below `walk_from` the character stands.
    float walk_from = 0.0F;
    float jog_from = 0.0F;
    float run_from = 0.0F;
    float sprint_from = 0.0F;
    WeaponClips bare_hands{};
    WeaponClips one_handed{};
    WeaponClips two_handed{};
    WeaponClips bow{};
    WeaponClips staff{};
    std::string block_raise{};
    std::string block_hold{};
    std::string jump_start{};
    std::string jump_air{};
    std::string jump_land{};
    FourWays dodge{};
    std::string hit{};
    std::string death{};
    std::string cast{};
    std::string buff{};
    /// Crossfade time of every layer (0.1 to 0.2 s look smooth).
    float crossfade_seconds = 0.0F;
    /// How long bare hands keep their fists up after a punch or a hit.
    float bare_hands_guard_seconds = 0.0F;

    /// The clip named `name`, or null. Points into `clips`.
    [[nodiscard]] const ClipInfo* clip(std::string_view name) const;
    /// Its length in seconds (1 for an unknown clip).
    [[nodiscard]] float duration(std::string_view name) const;
    [[nodiscard]] bool looping(std::string_view name) const;
    /// The stance and attack of a weapon style (none: bare hands).
    [[nodiscard]] const WeaponClips& weapon(std::optional<gameplay_api::WeaponStyle> style) const;
    /// What is wrong, naming the field.
    [[nodiscard]] std::expected<void, std::string> validate() const;

    [[nodiscard]] bool operator==(const LayeredAnimations&) const = default;
};

/// The three layers, bottom first.
enum class AnimationLayer : std::uint8_t { Base, Arms, Upper };

inline constexpr std::array<AnimationLayer, 3> animation_layers{AnimationLayer::Base, AnimationLayer::Arms,
                                                                AnimationLayer::Upper};

/// The word scripts use.
[[nodiscard]] std::string_view layer_name(AnimationLayer layer);

/// What a machine knows about a character this frame (all derived from shared state).
struct AnimatorInput {
    coresdk_math::Vec3 velocity{};
    /// Yaw the character faces (0 looks along -Z, positive turns left).
    float facing = 0.0F;
    bool grounded = false;
    std::optional<std::uint32_t> health{};
    gameplay_api::ShownActions shown{};
    bool guard_raised = false;
};

/// One clip of a layer with its weight and own time.
struct LayerClip {
    std::string clip{};
    float weight = 0.0F;
    /// Seconds into the clip.
    float time = 0.0F;
    bool looping = false;
    /// Playback rate this frame (time advances by `dt * rate`); gait clips take the shared phase instead.
    float rate = 1.0F;
    /// A gait clip: its time is the shared phase times its duration.
    bool in_phase = false;
};

/// Where a combo step's clip changes rate: its part before the hit plays over the step's wind-up, the rest over its
/// longest recovery (a chained step cuts it by starting the next clip).
struct ActionSplit {
    /// Seconds into the clip.
    float hit_time = 0.0F;
    /// The rate from the hit on.
    float after_rate = 1.0F;
};

/// A one-shot started by an event, with its rate.
struct Action {
    std::string clip{};
    /// Seconds since it started (in clip time: already scaled by `rate`).
    float time = 0.0F;
    float rate = 1.0F;
    /// Hold its last frame instead of ending (death).
    bool hold = false;
    /// A combo step: at the hit the rate changes to the recovery's (none: one rate throughout).
    std::optional<ActionSplit> split{};

    /// A one-shot of `clip` from its start at one `rate`.
    [[nodiscard]] static Action once(std::string_view clip, float rate);
    /// Moves on by `dt` seconds, changing rate at the split when it is passed.
    void advance(float dt);
};

/// How a melee attack of the combo plays its clip: the rate to the hit, so the clip's hit lands at the end of the
/// wind-up, and the rate after it, so the follow-through fills the recovery. Empty when the clip has no hit time or the
/// attack no wind-up (one rate then).
[[nodiscard]] std::optional<Action> combo_attack_action(const ClipInfo& clip, float windup, float recover);

/// The counts and readings an `Animator` compares with the next frame.
struct Seen {
    std::uint32_t attacks = 0;
    std::uint32_t abilities = 0;
    std::uint32_t dodges = 0;
    std::optional<std::uint32_t> health{};
    bool grounded = false;
    float airborne_seconds = 0.0F;
};

/// Every layered character's animation state on this machine (render only, not shared).
struct Animator {
    /// Shared locomotion phase, 0 to 1 (0: the left foot touches down).
    float phase = 0.0F;
    std::array<std::vector<LayerClip>, 3> layers{};
    /// A full-body one-shot (dodge, jump start, land, death).
    std::optional<Action> base_action{};
    /// An upper-body one-shot (attack, cast, buff, hit flinch).
    std::optional<Action> upper_action{};
    /// Block raise played, then the hold.
    std::optional<float> guard_time{};
    /// Seconds left of bare hands' raised fists.
    float fists_up = 0.0F;
    /// What was seen last frame, to notice a rise.
    std::optional<Seen> seen{};
    /// The clock stopped (`visuals.freeze`): the pose holds.
    bool frozen = false;
    /// A clip shown alone on the whole body at a fixed time (`visuals.pose`), for close-ups: name and seconds.
    std::optional<std::pair<std::string, float>> posed{};

    /// Advances by `dt` seconds with what is known about the character now. Pure.
    void step(const LayeredAnimations& animations, const AnimatorInput& input, float dt);
    /// The engine's clip list: every clip with weight, in its mask, at its time. A clip wanted on two layers at once
    /// plays on the lower one only (the engine lists a clip once).
    [[nodiscard]] std::vector<engine_api::ClipPlayback> playback(const LayeredAnimations& animations) const;
    /// The clips of a layer with weight above zero. Points into `layers`.
    [[nodiscard]] std::vector<const LayerClip*> playing(AnimationLayer layer) const;
};

/// The ground velocity relative to the facing: x to the right, y forward.
[[nodiscard]] coresdk_math::Vec2 relative_ground_velocity(coresdk_math::Vec3 velocity, float facing);

/// Weights of the forward, right, back and left clips for a movement direction relative to the facing (x right, y
/// forward): the two neighbouring directions share by angle.
[[nodiscard]] std::array<float, 4> direction_weights(coresdk_math::Vec2 relative);

/// The dodge clip for a direction relative to the look (x right, y forward): the nearest of the four; no direction is
/// forward. Points into `animations`.
[[nodiscard]] std::string_view dodge_clip(const LayeredAnimations& animations, coresdk_math::Vec2 direction);

/// The locomotion a ground speed and direction call for.
struct GaitChoice {
    /// Clips and their weights (summing to 1).
    std::vector<std::pair<std::string, float>> clips{};
    /// Playback rate: ground speed / the gait's speed.
    float rate = 1.0F;
    /// Seconds of one cycle of the gait's main clip (the phase's length at rate 1).
    float cycle = 1.0F;
};

/// Which locomotion clips play at `speed` (m/s) moving `relative` to the facing, or empty standing. Walk and sprint go
/// forward only; moving another way at those speeds uses the jog and run directions.
[[nodiscard]] std::optional<GaitChoice> gait_for(const LayeredAnimations& animations, float speed,
                                                 coresdk_math::Vec2 relative);

}  // namespace retreat::modules_character_visuals
