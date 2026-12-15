#include "retreat_module_death_return/module.hpp"

#include <iostream>
#include <string>
#include <vector>

#include "retreat_engine_api/schedule.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/schedule.hpp"

namespace retreat::modules_death_return {

namespace {

// Sends every player who died this tick home and asks for its revival.
void return_the_dead(engine_api::World& world) {
    const std::vector<gameplay_api::CombatantDied> died =
        gameplay_api::read_messages<gameplay_api::CombatantDied>(world);
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    for (const gameplay_api::CombatantDied& death : died) {
        if (death.faction != gameplay_api::CombatFaction::player() ||
            !world.has<gameplay_api::PlayingCharacter>(death.victim)) {
            continue;
        }
        const auto place = gameplay_api::city_arrival(world, death.victim);
        if (!place) {
            std::cerr << "death_return: the map has no home area spawn point to return to\n";
            continue;
        }
        gameplay_api::send_character_to(world, death.victim, *place);
        gameplay_api::write_message(world, gameplay_api::ReviveRequested{.target = death.victim});
    }
}

}  // namespace

void install_death_return(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("death_return.return_the_dead", &return_the_dead, {}, {},
                                           {std::string(gameplay_api::gameplay_rewards_set)}));
}

}  // namespace retreat::modules_death_return
