// The module preview of party: a second character, `Bea` (player 1), beside the demo character of `crawler_health`
// (`Demo`, player 0), which scripts select first. `preview.as <player>` chooses which of the two this machine plays, so
// one script can invite as one and accept as the other (chat's script uses it too).
#include "retreat_preview/preview.hpp"

#include <cstdint>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_party/module.hpp"

namespace retreat::preview {
namespace {

void spawn_companion(engine_api::World& world) {
    const gameplay_api::PlayerId player{.value = 1};
    const auto entity = world.spawn_named(gameplay_api::player_entity_name(player));
    if (!entity) {
        return;
    }
    world.add<gameplay_api::PlayerId>(*entity, player);
    world.add<gameplay_api::PlayingCharacter>(
        *entity, gameplay_api::PlayingCharacter{.id = {.value = "bea-1"}, .name = "Bea", .account = {.value = "bea"}});
    world.add<engine_api::Transform>(*entity, engine_api::Transform{.translation = {3.0F, 0.9F, 0.0F}});
    world.add<gameplay_api::InArea>(*entity, gameplay_api::InArea{.area = {.value = "demo"}});
}

engine_api::CommandResult as_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto player = args.parse<std::uint32_t>(0, "player");
    if (!player) {
        return std::unexpected(player.error());
    }
    world.resource<gameplay_api::SoloPlayer>().player = gameplay_api::PlayerId{.value = *player};
    return engine_api::CommandOutcome::proceed();
}

}  // namespace

void preview_party(engine_api::App& app) {
    modules_party::install_party(app);
    app.add_system(engine_api::Schedule::Startup, engine_api::system_desc("preview.spawn_companion", &spawn_companion));
    engine_api::register_command(app, "preview.as", "preview.as <player>", &as_command);
}

}  // namespace retreat::preview
