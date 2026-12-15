// The module preview of minimap: the module with its default looks. Its scripts select `crawler_health` first (the
// demo character `player_0` in the home area `demo`) and `arena` for walls. `preview.mark <name> <entrance|extraction|
// reveal|party> <x> <z>` puts a map mark there.
#include "retreat_preview/preview.hpp"

#include <string>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_module_minimap/module.hpp"

namespace retreat::preview {
namespace {

engine_api::CommandResult mark_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto count = args.expect_count(4); !count) {
        return std::unexpected(count.error());
    }
    const auto name = args.parse<std::string>(0, "name");
    const auto kind = args.parse<std::string>(1, "kind");
    const auto x = args.parse<float>(2, "x");
    const auto z = args.parse<float>(3, "z");
    if (!name || !kind || !x || !z) {
        return std::unexpected(!name ? name.error() : (!kind ? kind.error() : (!x ? x.error() : z.error())));
    }
    gameplay_api::MarkerKind marker = gameplay_api::MarkerKind::EntrancePortal;
    if (*kind == "extraction") {
        marker = gameplay_api::MarkerKind::ExtractionPortal;
    } else if (*kind == "reveal") {
        marker = gameplay_api::MarkerKind::KillReveal;
    } else if (*kind == "party") {
        marker = gameplay_api::MarkerKind::PartyMember;
    } else if (*kind != "entrance") {
        return std::unexpected(args.failure("the kind is entrance, extraction, reveal or party, not `" + *kind + "`"));
    }
    const auto entity = world.spawn_named(*name);
    if (!entity) {
        return std::unexpected(args.failure("there is already an entity named `" + *name + "`"));
    }
    world.add<gameplay_api::MapMarker>(*entity, gameplay_api::MapMarker{.kind = marker});
    world.add<engine_api::NetPose>(*entity, engine_api::NetPose{.translation = {*x, 0.0F, *z}, .rotation = {}});
    return engine_api::CommandOutcome::proceed();
}

}  // namespace

void preview_minimap(engine_api::App& app) {
    modules_minimap::install_minimap(app);
    engine_api::register_command(app, "preview.mark", "preview.mark <name> <entrance|extraction|reveal|party> <x> <z>",
                                 &mark_command);
}

}  // namespace retreat::preview
