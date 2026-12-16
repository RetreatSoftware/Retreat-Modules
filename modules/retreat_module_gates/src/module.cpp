#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/schedule.hpp"

namespace retreat::modules_gates {

namespace api = engine_api;

const GateSlot* GatesConfig::slot(std::string_view dungeon) const {
    const auto found =
        std::ranges::find_if(slots, [&](const GateSlot& entry) { return entry.dungeon.value == dungeon; });
    return found == slots.end() ? nullptr : &*found;
}

const GateSpot* GatesConfig::spot(std::string_view name) const {
    const auto found = std::ranges::find_if(spots, [&](const GateSpot& entry) { return entry.name == name; });
    return found == spots.end() ? nullptr : &*found;
}

std::vector<std::string> GatesConfig::problems() const {
    std::vector<std::string> problems;
    for (const GateSlot& entry : slots) {
        if (slot(entry.dungeon.value) != &entry) {
            problems.push_back("dungeon `" + entry.dungeon.value + "` is listed twice in GatesConfig::slots");
        }
    }
    for (const GateSpot& entry : spots) {
        if (spot(entry.name) != &entry) {
            problems.push_back("gate spot `" + entry.name + "` is listed twice in GatesConfig::spots");
        }
    }
    const std::array<std::pair<const char*, float>, 6> positive{
        {{"spawn_every_seconds", spawn_every_seconds},
         {"lifetime_seconds", lifetime_seconds},
         {"close_after_clear_seconds", close_after_clear_seconds},
         {"reach", reach},
         {"rank_text_metres", rank_text_metres},
         {"announcement_seconds", announcement_seconds}}};
    for (const auto& [name, value] : positive) {
        if (!(std::isfinite(value) && value > 0.0F)) {
            problems.push_back("GatesConfig::" + std::string(name) + " must be more than 0, got " +
                               api::display_number(value));
        }
    }
    if (first_gate) {
        if (slot(first_gate->dungeon) == nullptr) {
            problems.push_back("GatesConfig::first_gate names dungeon `" + first_gate->dungeon +
                               "`, which is not in `slots`");
        }
        if (spot(first_gate->spot) == nullptr) {
            problems.push_back("GatesConfig::first_gate names spot `" + first_gate->spot +
                               "`, which is not in `spots`");
        }
    }
    return problems;
}

void install_gates(api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    api::World& world = app.world();
    const GatesConfig config = world.init_resource<GatesConfig>();
    const auto problems = config.problems();
    if (!problems.empty()) {
        std::string joined;
        for (const auto& problem : problems) {
            joined += (joined.empty() ? "" : "\n") + problem;
        }
        throw api::FatalError("invalid GatesConfig:\n" + joined);
    }
    // Until the first tick publishes it: no gate is open, so every slot is closed (nothing may spawn in a slot before
    // its gate opens).
    world.insert_resource(gameplay_api::ClosedDungeons{.areas = closed_slots(config.slots, {})});
    world.init_resource<GateClock>();
    api::register_command(app, "gates.open", "gates.open <dungeon> <spot> [shown rank]", &open_command);
    api::register_command(app, "gates.close", "gates.close <dungeon>", &close_command);
    api::register_command(app, "gates.spawn_now", "gates.spawn_now", &spawn_now_command);
    api::register_command(app, "assert.gates", "assert.gates <count>", &assert_count_command);
    api::register_command(app, "assert.gate", "assert.gate <dungeon> <open|cleared|closed>", &assert_gate_command);
    api::register_command(app, "assert.gate_rank_text", "assert.gate_rank_text <text...|none>",
                          &assert_rank_text_command);
    api::register_hud_widget(app, {.id = std::string(rank_widget),
                                   .anchor = api::HudAnchor::TopCenter,
                                   .kind = api::HudKind::text(20.0F),
                                   .visible = false});
    const auto fixed = api::Schedule::FixedUpdate;
    const std::string act(gameplay_api::gameplay_act_set);
    const std::string drops(gameplay_api::gameplay_drops_set);
    app.add_system(fixed, api::system_desc("gates.run", &run_gates, {}, {}, {act}));
    app.add_system(fixed, api::system_desc("gates.clear_on_boss", &clear_on_boss, {}, {}, {drops}));
    app.add_system(
        fixed, api::system_desc("gates.age_announcements", &age_announcements, {"gates.clear_on_boss"}, {}, {drops}));
    app.add_system(fixed, api::system_desc("gates.publish_closed_dungeons", &publish_closed_dungeons,
                                           {"gates.age_announcements"}, {}, {drops}));
    app.add_system(api::Schedule::Update, api::system_desc("gates.dress_gates", &dress_gates));
    app.add_system(api::Schedule::Update, api::system_desc("gates.show_rank_text", &show_rank_text));
}

}  // namespace retreat::modules_gates
