// The crawler readouts (port of `readout.rs`): one HUD text line per module at the top right (under the corner
// buttons, so item windows, which sit below the top-left panels, never cover them), on a dark panel, ordered by their
// widget ids (`hud_1_health`, `hud_2_vitals`, ...; one source of the order: the ids).
#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "retreat_engine_api/ui_hud.hpp"

namespace retreat::combat_kit {

// The panel behind every crawler readout line.
inline constexpr engine_api::SrgbColor readout_panel{0.0F, 0.0F, 0.0F, 0.55F};

struct ReadoutLine {
    std::string text;
    engine_api::SrgbColor color;
};

// Shows `line` in widget `id`, or hides it when empty. FatalError when the widget was never registered.
void set_readout(engine_api::UiHud& hud, std::string_view id, const std::optional<ReadoutLine>& line);

}  // namespace retreat::combat_kit
