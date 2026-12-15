// What characters look like. The numbers and names are data: a game inserts its own `CharacterVisualsConfig` before
// installing the module. Each player's color is the contract's `PlayerRoster`.
#pragma once

#include <expected>
#include <optional>
#include <string>
#include <vector>

#include "retreat_engine_api/render_smoothing.hpp"
#include "retreat_module_character_visuals/layered.hpp"
#include "retreat_module_character_visuals/outfit.hpp"

namespace retreat::modules_character_visuals {

/// One animation clip of the model.
struct Clip {
    /// The clip's name in the model file.
    std::string name{};
    /// Playback speed (1 is the file's own).
    float rate = 1.0F;
    /// For clips of moving: the ground speed (m/s) at which `rate` looks right; the playback then follows the
    /// character's speed. Empty plays at `rate` whatever the speed.
    std::optional<float> matched_speed{};

    [[nodiscard]] bool operator==(const Clip&) const = default;
};

/// An animated model and which clip shows what.
struct CharacterModel {
    /// A glTF path in the app's assets.
    std::string path{};
    /// Uniform scale. The model's origin must be at its feet.
    float scale = 1.0F;
    /// Turn that points the model's front to -Z, radians.
    float yaw = 0.0F;
    Clip idle{};
    Clip walk{};
    Clip run{};
    Clip air{};

    [[nodiscard]] bool operator==(const CharacterModel&) const = default;
};

/// A skinned character whose clips come from a separate file and play in layers (bone masks). It faces where its
/// player looks (`LookAngles`), so it can walk backwards and sideways.
struct LayeredModel {
    /// The skinned body, a glTF path in the app's assets (origin at the feet).
    std::string path{};
    float scale = 1.0F;
    /// Turn that points the model's front to -Z, radians.
    float yaw = 0.0F;
    LayeredAnimations animations{};

    [[nodiscard]] bool operator==(const LayeredModel&) const = default;
};

struct CharacterVisualsConfig {
    /// Empty draws the engine's plain shape with its facing.
    std::optional<CharacterModel> model{};
    /// A layered skinned character instead of `model` (set at most one of the two). The dead play its death clip
    /// instead of being hidden.
    std::optional<LayeredModel> layered{};
    /// Replace the model's texture with the player's color instead of tinting it.
    bool flat_colors = false;
    /// Color each player with its `PlayerRoster` color. Off keeps the model's own colors.
    bool tint_players = true;
    /// Ground speed below which a character stands (m/s).
    float idle_below = 0.5F;
    /// Ground speed from which a character runs (m/s).
    float run_from = 7.5F;
    /// Without the engine's ground readout, a vertical speed above this counts as airborne.
    float air_vertical_speed = 1.0F;
    /// How characters are drawn between ticks and corrections.
    engine_api::RenderSmoothing smoothing{.half_life = 0.08F, .snap_distance = 2.0F};
    /// How worn items look on a `layered` model (empty: equipment is not drawn). Each base at most once.
    std::vector<ItemLook> item_looks{};
    /// What is not drawn on a player seen from its own eyes (the contract's `SeenFromEyes`), on that machine only.
    EyeViewHides eye_view{};

    /// What is wrong, naming the field.
    [[nodiscard]] std::expected<void, std::string> validate() const;
};

}  // namespace retreat::modules_character_visuals
