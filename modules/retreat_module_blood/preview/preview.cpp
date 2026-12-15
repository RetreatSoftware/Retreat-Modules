// The module preview of blood: the module, plus `preview.bleed <name> <x> <y> <z> <damage>` that makes a body with hit
// points and hurts it, so a script sees the spray.
#include "retreat_preview/preview.hpp"

#include <cstdint>
#include <format>
#include <string>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_module_blood/module.hpp"

namespace retreat::preview {
namespace {

using engine_api::CommandArgs;
using engine_api::CommandOutcome;
using engine_api::CommandResult;

CommandResult body_command(engine_api::World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(4); !count) {
        return std::unexpected(count.error());
    }
    const auto name = args.parse<std::string>(0, "name");
    const auto x = args.parse<float>(1, "x");
    const auto y = args.parse<float>(2, "y");
    const auto z = args.parse<float>(3, "z");
    if (!name || !x || !y || !z) {
        return std::unexpected(!name ? name.error() : !x ? x.error() : !y ? y.error() : z.error());
    }
    const auto body = world.spawn_named(*name);
    if (!body) {
        return std::unexpected(args.failure(std::format("an entity named `{}` already exists", *name)));
    }
    world.add<gameplay_api::Health>(*body, gameplay_api::Health::full(100));
    world.add<engine_api::Transform>(*body, engine_api::Transform{.translation = {*x, *y, *z}});
    return CommandOutcome::proceed();
}

CommandResult hurt_command(engine_api::World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto name = args.parse<std::string>(0, "name");
    const auto damage = args.parse<std::uint32_t>(1, "damage");
    if (!name || !damage) {
        return std::unexpected(!name ? name.error() : damage.error());
    }
    const auto body = world.find_by_name(*name);
    if (!body || !world.has<gameplay_api::Health>(*body)) {
        return std::unexpected(args.failure(std::format("there is no body `{}` (make one with preview.body)", *name)));
    }
    world.get<gameplay_api::Health>(*body).apply_damage(*damage);
    return CommandOutcome::proceed();
}

}  // namespace

void preview_blood(engine_api::App& app) {
    modules_blood::install_blood(app);
    engine_api::register_command(app, "preview.body", "preview.body <name> <x> <y> <z>", &body_command);
    engine_api::register_command(app, "preview.hurt", "preview.hurt <name> <damage>", &hurt_command);
}

}  // namespace retreat::preview
