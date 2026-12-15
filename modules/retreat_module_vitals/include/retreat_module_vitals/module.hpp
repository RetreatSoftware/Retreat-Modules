// Vitals (crawler plan phase 3): stamina (attacks, sprint, dodge) and mana (spells), decided with the user. The pools
// are the contract's `Vitals` on every playing character's body (shared, so a client predicts its own spending); this
// module gives them, keeps their maximums equal to the body's `CharacterStats` (else VitalsConfig's bases) and
// regenerates them every tick: stamina only after its rest (spenders set the pause through
// `Vitals::try_spend_stamina`, with the usual value of their own config), mana always. The dead do not regenerate.
//
// Spending belongs to the modules that act (movement, melee, ranged, abilities), through the contract's `Vitals`
// methods, so this module is optional: without it nobody has pools and spenders do not check them.
//
// Commands: `vitals.set <entity> <stamina> <mana>` (scripts), `assert.vitals <entity> <stamina> <mana>` (whole
// points). Readout: "Stamina 80 / 100   Mana 40 / 50" (HUD widget `hud_2_vitals`).
#pragma once

#include <string_view>

#include "retreat_engine_api/app.hpp"
#include "retreat_module_vitals/config.hpp"

namespace retreat::modules_vitals {

// The HUD widget of this machine's pools.
inline constexpr std::string_view vitals_widget = "hud_2_vitals";

// Adds vitals. Insert a VitalsConfig first to change the numbers (FatalError naming the field when it is invalid).
void install_vitals(engine_api::App& app);

}  // namespace retreat::modules_vitals
