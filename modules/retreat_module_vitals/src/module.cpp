#include "retreat_module_vitals/module.hpp"

#include <array>
#include <cmath>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "systems.hpp"

namespace retreat::modules_vitals {

std::expected<void, gameplay_api::GameplayError> VitalsConfig::validate() const {
    const std::array<std::pair<std::string_view, float>, 2> rates{
        {{"stamina_per_second", stamina_per_second}, {"mana_per_second", mana_per_second}}};
    for (const auto& [field, value] : rates) {
        if (!(std::isfinite(value) && value >= 0.0F)) {
            return std::unexpected(gameplay_api::invalid_data(
                std::format("{} must be 0 or more, got {}", field, engine_api::display_number(value))));
        }
    }
    return {};
}

void install_vitals(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    engine_api::World& world = app.world();
    if (const auto valid = world.init_resource<VitalsConfig>().validate(); !valid) {
        throw engine_api::FatalError("invalid VitalsConfig: " + valid.error().message);
    }
    engine_api::register_command(app, "vitals.set", "vitals.set <entity> <stamina> <mana>", &set_command);
    engine_api::register_command(app, "assert.vitals", "assert.vitals <entity> <stamina> <mana>", &assert_command);
    engine_api::register_hud_widget(app, {.id = std::string(vitals_widget),
                                          .anchor = engine_api::HudAnchor::TopRight,
                                          .kind = engine_api::HudKind::text(20.0F),
                                          .visible = false});
    // In this order within the progress set: pools first, then their tops, then regeneration.
    const auto progress = [&app](const char* id, engine_api::SystemFn run, const char* after) {
        std::vector<std::string> afters;
        if (after != nullptr) {
            afters.emplace_back(after);
        }
        app.add_system(engine_api::Schedule::FixedUpdate,
                       engine_api::system_desc(id, run, std::move(afters), {},
                                               {std::string(gameplay_api::gameplay_progress_set)}));
    };
    progress("vitals.attach_vitals", &attach_vitals, nullptr);
    progress("vitals.follow_maximums", &follow_maximums, "vitals.attach_vitals");
    progress("vitals.regenerate_all", &regenerate_all, "vitals.follow_maximums");
    app.add_system(engine_api::Schedule::Update, engine_api::system_desc("vitals.show_readout", &show_readout));
}

}  // namespace retreat::modules_vitals
