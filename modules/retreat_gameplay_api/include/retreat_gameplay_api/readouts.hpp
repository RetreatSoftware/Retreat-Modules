// Which facts a HUD module draws itself (port of `readouts.rs`), so the modules that own a fact's plain text readout
// leave it out instead of showing it twice. The HUD module adds the facts it draws to ReadoutsCovered when it is
// added; each readout's module asks readout_covered before showing its line.
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

#include "retreat_engine_api/world.hpp"

namespace retreat::gameplay_api {

// A fact a readout shows.
enum class ReadoutFact : std::uint8_t {
    Health,    // hit points (`crawler_health`)
    Vitals,    // stamina and mana (`vitals`)
    Progress,  // level and experience (`progression`)
    Abilities  // the ability keys and cooldowns (`abilities`)
};

// The facts a HUD module draws (a resource; empty: none).
struct ReadoutsCovered {
    std::vector<ReadoutFact> facts;

    [[nodiscard]] bool covers(ReadoutFact fact) const {
        return std::ranges::contains(facts, fact);
    }
};

// Whether a HUD module draws `fact`, so its plain readout stays hidden.
[[nodiscard]] inline bool readout_covered(engine_api::World& world, ReadoutFact fact) {
    const ReadoutsCovered* covered = world.try_resource<ReadoutsCovered>();
    return covered != nullptr && covered->covers(fact);
}

}  // namespace retreat::gameplay_api
