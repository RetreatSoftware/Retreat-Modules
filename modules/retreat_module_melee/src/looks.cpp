// The readout and the crosshair, render only (port of `looks.rs`).
#include <cctype>
#include <optional>
#include <string>

#include "internal.hpp"
#include "retreat_combat_kit/readout.hpp"
#include "retreat_combat_kit/who.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_module_melee/module.hpp"

namespace retreat::modules_melee {

namespace {

[[nodiscard]] std::string lowercase(std::string_view text) {
    std::string lower(text);
    for (char& letter : lower) {
        letter = static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
    }
    return lower;
}

}  // namespace

// "Iron sword (one-handed)   Shield up" and the crosshair, for this machine's character.
void show_readout(engine_api::World& world) {
    auto body = combat_kit::local_body(world);
    if (body && !combat_kit::is_alive(world, *body)) {
        body.reset();
    }
    std::optional<MeleeWeapon> weapon;
    if (body) {
        weapon = melee_weapon(world, *body);
    }
    bool raised = false;
    if (body) {
        const auto* guard = world.try_get<const gameplay_api::Guard>(*body);
        raised = guard != nullptr && guard->raised;
    }
    std::optional<combat_kit::ReadoutLine> line;
    if (weapon) {
        const std::string guard_text = raised ? "   Shield up" : "";
        line = combat_kit::ReadoutLine{
            .text = weapon->name + " (" + lowercase(gameplay_api::label(weapon->profile.style)) + ")" + guard_text,
            .color = engine_api::SrgbColor(0.9F, 0.9F, 0.75F)};
    }
    auto& hud = world.resource<engine_api::UiHud>();
    combat_kit::set_readout(hud, combat_widget, line);
    const bool crosshair = weapon.has_value();
    const auto* state = hud.widget(crosshair_widget);
    if (state != nullptr && state->visible != crosshair) {
        if (!hud.set_visible(crosshair_widget, crosshair)) {
            return;  // the widget is missing: nothing to show
        }
    }
}

}  // namespace retreat::modules_melee
