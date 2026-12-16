// The module preview of gates: one slot (the portal previews' area `dungeon`, rank C) and one spot in front of the city
// spawn point, its gate open from the start. The scripts use it with entry_portals, whose demo scene makes the areas.
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_module_gates/module.hpp"

namespace retreat::preview {

void preview_gates(engine_api::App& app) {
    modules_gates::GatesConfig config;
    config.slots = {{.dungeon = {"dungeon"}, .rank = gameplay_api::GateRank::C}};
    config.spots = {{.name = "plaza", .feet = {0.0F, 0.0F, -3.0F}}};
    config.first_gate = modules_gates::FirstGate{.dungeon = "dungeon", .spot = "plaza"};
    config.misjudge_one_in = 0;
    app.insert_resource(config);
    modules_gates::install_gates(app);
}

}  // namespace retreat::preview
