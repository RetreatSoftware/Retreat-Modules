// Preview of retreat_module_abilities: the combat stage (a hero, training dummies), a demo ability catalog and the
// module with its default numbers; `preview.learn <ability>...` gives the hero abilities (progression does that in a
// game). Scripts: scripts/verify/cpp_module_abilities.cmds.
#include "retreat_preview/preview.hpp"

#include <format>
#include <string>
#include <vector>

#include "retreat_combat_kit/preview_setup.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/progression.hpp"
#include "retreat_gameplay_api/stats.hpp"
#include "retreat_module_abilities/module.hpp"

namespace retreat::preview {
namespace {

gameplay_api::AbilityCatalog demo_abilities() {
    const auto ability = [](const char* id, std::uint32_t mana, float cooldown_seconds,
                            gameplay_api::AbilityEffect effect) {
        return gameplay_api::AbilityDef{
            .id = id, .name = id, .mana = mana, .stamina = 0, .cooldown_seconds = cooldown_seconds, .effect = effect};
    };
    return gameplay_api::AbilityCatalog{
        .abilities = {
            ability("cleave", 0, 2.0F, gameplay_api::AbilityEffect::strike(150.0F, 2.5F, 15)),
            ability("nova", 10, 2.0F, gameplay_api::AbilityEffect::burst(3.0F, 10)),
            ability("spark", 8, 1.0F, gameplay_api::AbilityEffect::bolt(28.0F, 30.0F, 0.2F, 12)),
            ability("mend", 5, 1.0F, gameplay_api::AbilityEffect::heal(30)),
            ability("rally", 0, 0.0F, gameplay_api::AbilityEffect::buff(gameplay_api::StatKind::Strength, 5, 4.0F)),
            ability("leap", 0, 1.0F, gameplay_api::AbilityEffect::dash(15.0F, 0.25F))}};
}

engine_api::CommandResult learn_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (args.rest(0).empty()) {
        return std::unexpected(args.failure("give at least one ability id"));
    }
    const auto solo = world.resource<gameplay_api::SoloPlayer>().player;
    if (!solo) {
        return std::unexpected(args.failure("run preview.hero first"));
    }
    const auto body = world.find_by_name(gameplay_api::player_entity_name(*solo));
    if (!body) {
        return std::unexpected(args.failure("run preview.hero first"));
    }
    gameplay_api::KnownAbilities known;
    for (const std::string& id : args.rest(0)) {
        known.abilities.push_back(id);
    }
    world.add<gameplay_api::KnownAbilities>(*body, known);
    return engine_api::CommandOutcome::proceed();
}

}  // namespace

void preview_abilities(engine_api::App& app) {
    combat_kit::preview::install_combat_stage(app);
    app.insert_resource(demo_abilities());
    modules_abilities::install_abilities(app);
    engine_api::register_command(app, "preview.learn", "preview.learn <ability>...", &learn_command);
}

}  // namespace retreat::preview
