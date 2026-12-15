// The health line and the test panel (port of `show_readout` and `show_test_panel` of rules.rs).
#include "retreat_combat_kit/readout.hpp"

#include <format>
#include <optional>

#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/readouts.hpp"
#include "retreat_module_crawler_health/config.hpp"
#include "retreat_module_crawler_health/module.hpp"
#include "systems.hpp"

namespace retreat::modules_crawler_health {

namespace {

[[nodiscard]] std::optional<gameplay_api::PlayingBody> local_playing_body(engine_api::World& world) {
    const auto player = gameplay_api::local_player_id(world.resource<engine_api::NetLocalClient>(),
                                                      world.resource<gameplay_api::SoloPlayer>());
    return player ? gameplay_api::playing_body(world, *player) : std::nullopt;
}

}  // namespace

// "Health 90 / 100" for this machine's character.
void show_readout(engine_api::World& world) {
    std::optional<combat_kit::ReadoutLine> line;
    const auto body = local_playing_body(world);
    const auto* health = body ? world.try_get<const gameplay_api::Health>(body->entity) : nullptr;
    if (health != nullptr) {
        if (health->is_alive()) {
            line = combat_kit::ReadoutLine{.text = std::format("Health {} / {}", health->current(), health->max()),
                                           .color = engine_api::SrgbColor(0.95F, 0.45F, 0.45F)};
        } else {
            line = combat_kit::ReadoutLine{.text = "Dead", .color = engine_api::SrgbColor(1.0F, 0.2F, 0.2F)};
        }
    }
    // A HUD module that draws hit points itself covers this line (contract ReadoutsCovered).
    if (gameplay_api::readout_covered(world, gameplay_api::ReadoutFact::Health)) {
        line.reset();
    }
    combat_kit::set_readout(world.resource<engine_api::UiHud>(), health_widget, line);
}

// The test panel shows while this machine plays, when test commands are on.
void show_test_panel(engine_api::World& world) {
    const bool wanted = world.resource<CrawlerHealthConfig>().test_commands && local_playing_body(world).has_value();
    auto& panels = world.resource<engine_api::UiPanels>();
    if (panels.is_visible(test_panel) != wanted) {
        const auto set = panels.set_visible(test_panel, wanted);
        static_cast<void>(set.value());
    }
}

}  // namespace retreat::modules_crawler_health
