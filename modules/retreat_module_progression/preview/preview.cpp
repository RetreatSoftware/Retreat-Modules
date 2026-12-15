// The module preview of progression: the module with its default numbers and one placeholder class (the testbed's
// game data is Dungeon-Crawler's). The test commands and panel are on so a script can give experience.
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_gameplay_api/progression.hpp"
#include "retreat_gameplay_api/stats.hpp"
#include "retreat_module_progression/config.hpp"
#include "retreat_module_progression/module.hpp"

namespace retreat::preview {

void preview_progression(engine_api::App& app) {
    app.insert_resource(gameplay_api::AbilityCatalog{
        .abilities = {gameplay_api::AbilityDef{.id = "cleave",
                                               .name = "Cleave",
                                               .mana = 0,
                                               .stamina = 10,
                                               .cooldown_seconds = 6.0F,
                                               .effect = gameplay_api::AbilityEffect::heal(1)}}});
    app.insert_resource(gameplay_api::ClassCatalog{
        .choose_at_level = 10,
        .classes = {gameplay_api::ClassDef{.id = "warrior",
                                           .name = "Warrior",
                                           .per_level = gameplay_api::Stats(1, 0, 0, 1),
                                           .abilities = {{.level = 10, .ability = "cleave", .enabled = true}}}}});
    modules_progression::ProgressionConfig config;
    config.test_commands = true;
    app.insert_resource(config);
    modules_progression::install_progression(app);
}

}  // namespace retreat::preview
