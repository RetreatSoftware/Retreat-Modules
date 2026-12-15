#include "retreat_module_progression/module.hpp"

#include <array>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/progression.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "systems.hpp"

namespace retreat::modules_progression {

std::expected<void, gameplay_api::GameplayError> ProgressionConfig::validate() const {
    if (max_level == 0 || curve.first == 0) {
        return std::unexpected(gameplay_api::invalid_data("max_level and curve.first must be at least 1"));
    }
    if (level_up_sound) {
        if (const auto valid = level_up_sound->validate(); !valid) {
            return std::unexpected(
                gameplay_api::invalid_data(std::format("level_up_sound: {}", valid.error().message)));
        }
    }
    return {};
}

void install_progression(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    engine_api::World& world = app.world();
    if (const auto valid = world.init_resource<ProgressionConfig>().validate(); !valid) {
        throw engine_api::FatalError("invalid ProgressionConfig: " + valid.error().message);
    }
    const ProgressionConfig config = world.resource<ProgressionConfig>();
    const auto classes = world.resource<gameplay_api::ClassCatalog>();
    engine_api::register_command(app, "progression.choose_class", "progression.choose_class <class>",
                                 &choose_class_command);
    engine_api::register_command(app, "progression.test_xp", "progression.test_xp <amount>", &test_xp_command);
    engine_api::register_command(app, "assert.progress", "assert.progress <entity> <level> <xp>",
                                 &assert_progress_command);
    engine_api::register_command(app, "assert.class", "assert.class <entity> <class|none>", &assert_class_command);
    engine_api::register_command(app, "assert.stats", "assert.stats <entity> <str> <agi> <int> <vit>",
                                 &assert_stats_command);
    engine_api::register_command(app, "assert.knows", "assert.knows <entity> <ability>", &assert_knows_command);
    engine_api::allow_client_command(app, "progression.choose_class");
    engine_api::register_panel(app,
                               {.id = std::string(test_panel),
                                .title = "Progression (test)",
                                .anchor = engine_api::PanelAnchor::TopLeft,
                                .direction = engine_api::PanelDirection::Column,
                                .entries = {{.id = "xp",
                                             .label = std::format("Get {} XP (test)", config.test_xp),
                                             .command_line = std::format("progression.test_xp {}", config.test_xp)}},
                                .visible = false});
    // One button per class of the data, in its order.
    std::vector<engine_api::UiButtonEntry> class_entries;
    class_entries.reserve(classes.classes.size());
    for (const gameplay_api::ClassDef& class_def : classes.classes) {
        class_entries.push_back(
            engine_api::UiButtonEntry{.id = class_def.id,
                                      .label = class_def.name,
                                      .command_line = std::format("progression.choose_class {}", class_def.id)});
    }
    engine_api::register_panel(app, {.id = std::string(class_panel),
                                     .title = "Choose your class",
                                     .anchor = engine_api::PanelAnchor::Center,
                                     .direction = engine_api::PanelDirection::Column,
                                     .entries = std::move(class_entries),
                                     .visible = false});
    engine_api::register_hud_widget(app, {.id = std::string(progress_widget),
                                          .anchor = engine_api::HudAnchor::TopRight,
                                          .kind = engine_api::HudKind::text(20.0F),
                                          .visible = false});
    engine_api::register_hud_widget(app, {.id = std::string(stats_widget),
                                          .anchor = engine_api::HudAnchor::TopRight,
                                          .kind = engine_api::HudKind::text(18.0F),
                                          .visible = false});
    const std::array<std::pair<const char*, engine_api::SystemFn>, 4> progress{{
        {"progression.attach_progress", &attach_progress},
        {"progression.award_xp", &award_xp},
        {"progression.derive_all", &derive_all},
        {"progression.save_changed", &save_changed},
    }};
    const char* previous = nullptr;
    for (const auto& [id, run] : progress) {
        std::vector<std::string> afters;
        if (previous != nullptr) {
            afters.emplace_back(previous);
        }
        app.add_system(engine_api::Schedule::FixedUpdate,
                       engine_api::system_desc(id, run, std::move(afters), {},
                                               {std::string(gameplay_api::gameplay_progress_set)}));
        previous = id;
    }
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("progression.play_level_sounds", &play_level_sounds,
                                           {std::string(gameplay_api::gameplay_progress_set)}));
    app.add_system(engine_api::Schedule::Update, engine_api::system_desc("progression.show_readouts", &show_readouts));
    app.add_system(engine_api::Schedule::Update, engine_api::system_desc("progression.show_panels", &show_panels));
    if (config.test_commands) {
        engine_api::allow_client_command(app, "progression.test_xp");
    }
}

}  // namespace retreat::modules_progression
