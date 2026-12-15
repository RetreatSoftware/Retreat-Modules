#include "retreat_module_match/module.hpp"

#include <string>

#include "internal.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_module_match/match_number.hpp"
#include "sounds.hpp"

namespace retreat::modules_match {

void install_match(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    engine_api::World& world = app.world();
    world.init_resource<MatchConfig>();
    if (const auto valid = world.resource<MatchConfig>().validate(); !valid) {
        throw engine_api::FatalError("invalid MatchConfig: " + valid.error().message);
    }
    world.init_resource<MatchSoundMemory>();
    engine_api::register_net_state<MatchNumber>(world);
    register_match_commands(app);

    const std::string match_set(gameplay_api::gameplay_match_set);
    app.add_system(
        engine_api::Schedule::FixedUpdate,
        engine_api::system_desc("match.start_with_first_player", &start_with_first_player, {}, {}, {match_set}));
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("match.score_and_advance", &score_and_advance,
                                           {"match.start_with_first_player"}, {}, {match_set}));
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("match.play_sounds", &play_match_sounds,
                                           {std::string(gameplay_api::gameplay_restart_set)}));
}

}  // namespace retreat::modules_match
