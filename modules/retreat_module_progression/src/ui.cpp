// What this machine shows: the readouts and the panels. Render only (port of ui.rs).
#include <format>
#include <optional>
#include <string>
#include <utility>

#include "retreat_combat_kit/readout.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/progression.hpp"
#include "retreat_gameplay_api/readouts.hpp"
#include "retreat_gameplay_api/stats.hpp"
#include "retreat_module_progression/config.hpp"
#include "retreat_module_progression/module.hpp"
#include "systems.hpp"

namespace retreat::modules_progression {

namespace {

// The progress and stats of this machine's character.
struct LocalState {
    gameplay_api::CharacterProgress progress;
    std::optional<gameplay_api::CharacterStats> stats;
};

[[nodiscard]] std::optional<LocalState> local_state(engine_api::World& world) {
    const auto player = gameplay_api::local_player_id(world.resource<engine_api::NetLocalClient>(),
                                                      world.resource<gameplay_api::SoloPlayer>());
    if (!player) {
        return std::nullopt;
    }
    const auto body = gameplay_api::playing_body(world, *player);
    if (!body) {
        return std::nullopt;
    }
    const auto* progress = world.try_get<const gameplay_api::CharacterProgress>(body->entity);
    if (progress == nullptr) {
        return std::nullopt;
    }
    const auto* stats = world.try_get<const gameplay_api::CharacterStats>(body->entity);
    return LocalState{.progress = *progress, .stats = stats != nullptr ? std::optional(*stats) : std::nullopt};
}

}  // namespace

void show_readouts(engine_api::World& world) {
    const std::optional<LocalState> state = local_state(world);
    const auto classes = world.resource<gameplay_api::ClassCatalog>();
    std::optional<combat_kit::ReadoutLine> progress_line;
    if (state) {
        const gameplay_api::ClassDef* class_def =
            state->progress.class_id ? classes.class_of(*state->progress.class_id) : nullptr;
        const std::string class_name = class_def != nullptr ? class_def->name : "Adventurer";
        const std::string xp = state->progress.xp_to_next == 0
                                   ? "highest level"
                                   : std::format("XP {} / {}", state->progress.xp, state->progress.xp_to_next);
        progress_line =
            combat_kit::ReadoutLine{.text = std::format("Level {} {}   {}", state->progress.level, class_name, xp),
                                    .color = engine_api::SrgbColor(1.0F, 0.85F, 0.4F)};
    }
    std::optional<combat_kit::ReadoutLine> stats_line;
    if (state && state->stats && world.resource<ProgressionConfig>().show_stats_line) {
        stats_line = combat_kit::ReadoutLine{.text = state->stats->stats.describe(),
                                             .color = engine_api::SrgbColor(0.85F, 0.85F, 0.85F)};
    }
    // A HUD module that draws level and experience itself covers that line (contract ReadoutsCovered); the stats line
    // stays.
    if (gameplay_api::readout_covered(world, gameplay_api::ReadoutFact::Progress)) {
        progress_line.reset();
    }
    auto& hud = world.resource<engine_api::UiHud>();
    combat_kit::set_readout(hud, progress_widget, progress_line);
    combat_kit::set_readout(hud, stats_widget, stats_line);
}

void show_panels(engine_api::World& world) {
    const std::optional<LocalState> state = local_state(world);
    const auto classes = world.resource<gameplay_api::ClassCatalog>();
    const bool choosing = !classes.classes.empty() && state && !state->progress.class_id &&
                          state->progress.level >= classes.choose_at_level;
    const bool testing = world.resource<ProgressionConfig>().test_commands && state.has_value();
    auto& panels = world.resource<engine_api::UiPanels>();
    for (const auto& [panel, wanted] : {std::pair{class_panel, choosing}, std::pair{test_panel, testing}}) {
        if (panels.is_visible(panel) != wanted) {
            const auto set = panels.set_visible(panel, wanted);
            static_cast<void>(set.value());
        }
    }
}

}  // namespace retreat::modules_progression
