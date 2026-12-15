// The module preview of pvp_rules: the module, plus `preview.fighter <name> <player|monster> <x> <y> <z>` that makes a
// combatant and `preview.kill <victim> <killer|none>` that writes the CombatantDied the health module would, so a
// script sees the kill reveal.
#include "retreat_preview/preview.hpp"

#include <format>
#include <string>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_module_pvp_rules/module.hpp"

namespace retreat::preview {
namespace {

using engine_api::CommandArgs;
using engine_api::CommandOutcome;
using engine_api::CommandResult;

CommandResult fighter_command(engine_api::World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(5); !count) {
        return std::unexpected(count.error());
    }
    const auto name = args.parse<std::string>(0, "name");
    const auto side = args.parse<std::string>(1, "player or monster");
    const auto x = args.parse<float>(2, "x");
    const auto y = args.parse<float>(3, "y");
    const auto z = args.parse<float>(4, "z");
    if (!name || !side || !x || !y || !z) {
        return std::unexpected(!name   ? name.error()
                               : !side ? side.error()
                               : !x    ? x.error()
                               : !y    ? y.error()
                                       : z.error());
    }
    if (*side != "player" && *side != "monster") {
        return std::unexpected(args.failure("give player or monster"));
    }
    const auto body = world.spawn_named(*name);
    if (!body) {
        return std::unexpected(args.failure(std::format("an entity named `{}` already exists", *name)));
    }
    world.add<gameplay_api::CombatFaction>(
        *body, *side == "player" ? gameplay_api::CombatFaction::player() : gameplay_api::CombatFaction::monster());
    world.add<engine_api::Transform>(*body, engine_api::Transform{.translation = {*x, *y, *z}});
    return CommandOutcome::proceed();
}

CommandResult kill_command(engine_api::World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto victim_name = args.parse<std::string>(0, "victim");
    const auto killer_name = args.parse<std::string>(1, "killer or none");
    if (!victim_name || !killer_name) {
        return std::unexpected(!victim_name ? victim_name.error() : killer_name.error());
    }
    const auto victim = world.find_by_name(*victim_name);
    if (!victim || !world.has<gameplay_api::CombatFaction>(*victim)) {
        return std::unexpected(args.failure(std::format("there is no fighter `{}`", *victim_name)));
    }
    std::optional<engine_api::Entity> killer;
    if (*killer_name != "none") {
        const auto found = world.find_by_name(*killer_name);
        if (!found) {
            return std::unexpected(args.failure(std::format("there is no fighter `{}`", *killer_name)));
        }
        killer = *found;
    }
    gameplay_api::write_message(
        world, gameplay_api::CombatantDied{.victim = *victim,
                                           .faction = world.get<gameplay_api::CombatFaction>(*victim),
                                           .killer = killer,
                                           .position = world.get<engine_api::Transform>(*victim).translation});
    return CommandOutcome::proceed();
}

}  // namespace

void preview_pvp_rules(engine_api::App& app) {
    modules_pvp_rules::install_pvp_rules(app);
    engine_api::register_command(app, "preview.fighter", "preview.fighter <name> <player|monster> <x> <y> <z>",
                                 &fighter_command);
    engine_api::register_command(app, "preview.kill", "preview.kill <victim> <killer|none>", &kill_command);
}

}  // namespace retreat::preview
