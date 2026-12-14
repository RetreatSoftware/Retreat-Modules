#include "retreat_combat_kit/readout.hpp"

#include <expected>
#include <format>

#include "retreat_engine_api/error.hpp"

namespace retreat::combat_kit {

namespace {
void require(const std::expected<void, std::string>& result, std::string_view id) {
    if (!result) {
        throw engine_api::FatalError(
            std::format("readout `{}` is not a registered HUD widget ({}); register it first", id, result.error()));
    }
}
}  // namespace

void set_readout(engine_api::UiHud& hud, std::string_view id, const std::optional<ReadoutLine>& line) {
    const engine_api::HudState* state = hud.widget(id);
    if (!line) {
        if (state != nullptr && state->visible) {
            require(hud.set_visible(id, false), id);
        }
        return;
    }
    const engine_api::HudStyle style{.color = line->color, .panel = readout_panel};
    if (state == nullptr || state->text != line->text) {
        require(hud.set_text(id, line->text), id);
    }
    require(hud.set_style(id, style), id);
    require(hud.set_visible(id, true), id);
}

}  // namespace retreat::combat_kit
