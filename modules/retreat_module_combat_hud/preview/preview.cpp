// The module preview of the combat HUD: the arena's players (names and colors, in player order) and the HUD's own
// numbers. Sounds stay off: the preview has no sound files.
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_gameplay_api/roster.hpp"
#include "retreat_module_combat_hud/config.hpp"
#include "retreat_module_combat_hud/module.hpp"

namespace retreat::preview {

void preview_combat_hud(engine_api::App& app) {
    const auto entry = [](const char* name, float red, float green, float blue) {
        return gameplay_api::RosterEntry{.name = name, .color = engine_api::SrgbColor{red, green, blue}};
    };
    app.world().insert_resource(gameplay_api::PlayerRoster{
        .entries = {entry("Red", 0.85F, 0.12F, 0.1F), entry("Blue", 0.12F, 0.35F, 0.95F),
                    entry("Green", 0.15F, 0.7F, 0.2F), entry("Yellow", 0.95F, 0.8F, 0.1F),
                    entry("Purple", 0.55F, 0.2F, 0.85F), entry("Orange", 0.95F, 0.45F, 0.05F),
                    entry("Cyan", 0.1F, 0.8F, 0.85F), entry("White", 0.92F, 0.92F, 0.92F)}});
    app.world().insert_resource(modules_combat_hud::CombatHudConfig{});
    modules_combat_hud::install_combat_hud(app);
}

}  // namespace retreat::preview
