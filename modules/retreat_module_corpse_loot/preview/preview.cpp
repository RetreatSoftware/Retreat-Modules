// The module preview of corpse_loot: the corpse module on top of the demo character. A script runs `corpse_demo.die`
// (only here, in the preview: the game's damage modules write the death) to kill the character; its bag and worn items
// then lie in a corpse at its feet. The same preview setup as the item modules gives the character (`items_demo.play`).
#include "retreat_preview/preview.hpp"

#include <expected>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_module_corpse_loot/module.hpp"
#include "retreat_preview/demo_items.hpp"

namespace retreat::preview {

namespace {

// `corpse_demo.die`: the demo character dies where it stands (a player's death, as the damage modules write it).
engine_api::CommandResult die_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    const auto solo = world.resource<gameplay_api::SoloPlayer>().player;
    const auto playing = solo ? gameplay_api::playing_body(world, *solo) : std::nullopt;
    if (!playing) {
        return std::unexpected(args.failure("no character is playing: run items_demo.play first"));
    }
    gameplay_api::write_message(
        world, gameplay_api::CombatantDied{.victim = playing->entity,
                                           .faction = gameplay_api::CombatFaction::player(),
                                           .killer = std::nullopt,
                                           .position = world.get<engine_api::Transform>(playing->entity).translation});
    return engine_api::CommandOutcome::proceed();
}

}  // namespace

void preview_corpse_loot(engine_api::App& app) {
    modules_corpse_loot::install_corpse_loot(app);
    demo_items::add_demo_character(app);
    engine_api::register_command(app, "corpse_demo.die", "corpse_demo.die", &die_command);
}

}  // namespace retreat::preview
