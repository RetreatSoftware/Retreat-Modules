// How monsters are drawn: model, clips and glow (game data; port of the looks types of `lib.rs`). The rules that play
// them are in animate.hpp and looks.hpp.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/animation_playback.hpp"

namespace retreat::modules_monsters {

// One clip of a monster's model: its name in the file and its length.
struct MonsterClip {
    std::string name;
    float seconds = 0.0F;

    [[nodiscard]] bool operator==(const MonsterClip&) const = default;
};

// A locomotion clip and the ground speed it was made for (empty: it plays at rate 1 whatever the speed).
struct MonsterGait {
    MonsterClip clip{};
    std::optional<float> speed{};

    [[nodiscard]] bool operator==(const MonsterGait&) const = default;
};

// The attack clip and when in it the attack lands (its documented hit time).
struct MonsterAttackClip {
    MonsterClip clip{};
    float hit_seconds = 0.0F;

    [[nodiscard]] bool operator==(const MonsterAttackClip&) const = default;
};

// One clip of a special's sequence and when it starts, seconds from the special's start.
struct MonsterSpecialPart {
    MonsterClip clip{};
    float starts_at = 0.0F;

    [[nodiscard]] bool operator==(const MonsterSpecialPart&) const = default;
};

// The clip showing at a time in a special's sequence: the clip and the time inside it.
struct MonsterSpecialClipAt {
    const MonsterClip* clip = nullptr;
    float time = 0.0F;
};

// The clips a special plays one after the other from its start (each at rate 1), and the time in the sequence its hit
// lands (equal to the kind's MonsterSpecial::hit_seconds, checked).
struct MonsterSpecialClips {
    std::vector<MonsterSpecialPart> parts{};
    float hit_seconds = 0.0F;

    // The clip showing `seconds` after the special's start and its time (a part holds its last frame until the next
    // starts), or nothing once the last part has ended. The clip points into this value.
    [[nodiscard]] std::optional<MonsterSpecialClipAt> at(float seconds) const;
    // Seconds from the start to the end of the last part.
    [[nodiscard]] float seconds() const;
    [[nodiscard]] bool operator==(const MonsterSpecialClips&) const = default;
};

// The hit flinch and the bone mask it plays on over movement (empty: only standing).
struct MonsterHitClip {
    MonsterClip clip{};
    std::optional<std::string> moving_mask{};

    [[nodiscard]] bool operator==(const MonsterHitClip&) const = default;
};

// Which clip of a model shows what (rules: animate.hpp). Missing clips are simply not played.
struct MonsterClips {
    MonsterClip idle{};
    MonsterGait walk{};
    // Faster than run_from it runs (empty: it walks at every speed).
    std::optional<MonsterGait> run{};
    // Backing away without turning (empty: the walk is used).
    std::optional<MonsterGait> walk_back{};
    // Ground speeds (m/s): below walk_from it stands, from run_from it runs.
    float walk_from = 0.0F;
    float run_from = 0.0F;
    // Played from the start of the wind-up so its hit time lands at the wind-up's end.
    std::optional<MonsterAttackClip> attack{};
    // Each special's sequence, in the order of MonsterKind::specials.
    std::vector<MonsterSpecialClips> specials{};
    std::optional<MonsterHitClip> hit{};
    // Played while noticing.
    std::optional<MonsterClip> notice{};
    // Played on death and held.
    std::optional<MonsterClip> death{};
    // Crossfade time of every change (0.1 to 0.2 s look smooth).
    float crossfade_seconds = 0.0F;

    [[nodiscard]] bool operator==(const MonsterClips&) const = default;
};

// One material's own glow curves (clip name and curve, -1 to 1 per frame at MonsterGlow::fps).
struct MonsterMaterialCurves {
    std::string material;
    std::vector<std::pair<std::string, std::vector<float>>> curves{};

    [[nodiscard]] bool operator==(const MonsterMaterialCurves&) const = default;
};

// One clip a body shows, for mixing glow curves: its name, weight and time.
struct MonsterGlowClip {
    std::string clip;
    float weight = 0.0F;
    float time = 0.0F;
};

// How a model's glowing materials follow its clips (the Crystal Crawler's crystals). Each clip may carry a glow curve,
// one value per frame from -1 to 1: 0 is the material's own glow, 1 full, -1 dark. The curves of the clips the whole
// body shows are mixed by their weights; full_materials follow the whole curve and dark_materials only its dark half;
// own_curves give a material its own curves instead.
struct MonsterGlow {
    // Frames per second of the curves (the clips' own frame rate).
    float fps = 0.0F;
    std::vector<std::pair<std::string, std::vector<float>>> curves{};
    std::vector<std::string> full_materials{};
    std::vector<std::string> dark_materials{};
    // The emissive multiple a curve value of 1 means (the material's own glow is 1).
    float full_factor = 0.0F;
    std::vector<MonsterMaterialCurves> own_curves{};

    [[nodiscard]] std::vector<std::string> problems(const std::string& owner) const;
    // The emissive multiple of each material with its own curves for the clips the whole body shows.
    [[nodiscard]] std::vector<std::pair<std::string, float>> own_factors(
        const std::vector<MonsterGlowClip>& clips) const;
    // The curve of `clip` at `seconds` (linear between frames, held after the last), empty when it has no curve.
    [[nodiscard]] std::optional<float> sample(const std::string& clip, float seconds) const;
    // The emissive multiples of the full and the dark materials for a curve value.
    [[nodiscard]] std::pair<float, float> factors(float value) const;
    [[nodiscard]] bool operator==(const MonsterGlow&) const = default;
};

// The glow curve value of what the whole body shows: the curves of `clips` mixed by weight; clips without a curve count
// as 0.
[[nodiscard]] float glow_curve_value(const MonsterGlow& glow, const std::vector<MonsterGlowClip>& clips);

// A model monsters are drawn with (none in MonstersConfig::model and no MonsterKind::model: a plain capsule).
struct MonsterModel {
    // A glTF path in the app's assets, origin at the feet.
    std::string path;
    float scale = 1.0F;
    // Turn that points the model's front to -Z, radians.
    float yaw = 0.0F;
    // A glTF file with the clips, bound by joint name (empty: the model's own clips).
    std::optional<std::string> clips_file{};
    // Bone masks the clips may play on.
    std::vector<engine_api::BoneMask> masks{};
    MonsterClips clips{};
    // Colored by its kind's color (flat, replacing the texture) and red while winding up. Off keeps the model's own
    // colors, and its attack clip is the telegraph.
    bool tinted = true;
    // Glowing materials that follow the clips (empty: their own glow always).
    std::optional<MonsterGlow> glow{};

    // Every problem of the model's data (empty when valid), naming `owner`.
    [[nodiscard]] std::vector<std::string> problems(const std::string& owner) const;
    [[nodiscard]] bool operator==(const MonsterModel&) const = default;
};

}  // namespace retreat::modules_monsters
