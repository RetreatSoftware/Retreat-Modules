// The `Monster` component: what a monster is and what it is doing (shared; its looks follow).
#pragma once

#include <cstdint>
#include <string>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_module_monsters/mode.hpp"

namespace retreat::modules_monsters {

struct Monster {
    std::string kind;
    std::string spot;
    Mode mode = Mode::Idle;
    // Swings so far: a rise shows a swing (and plays its bite).
    std::uint32_t swings = 0;
    // Hits that took points without killing: a rise plays its hurt cry.
    std::uint32_t hurts = 0;
    // Idle chitters so far: a rise plays one (sounds).
    std::uint32_t chitters = 0;
    // Specials that landed so far: a rise plays the special's hit sound.
    std::uint32_t specials = 0;
    // Which of its kind's specials runs (or ran last): the index in MonsterKind::specials, set in the tick one starts,
    // so every machine draws, plays and hears that one.
    std::uint32_t special = 0;

    static constexpr engine_api::NetStateInfo net{.id = "monsters.monster"};
    static void net_fields(auto& self, auto&& field) {
        field("kind", self.kind);
        field("spot", self.spot);
        field("mode", self.mode);
        field("swings", self.swings);
        field("hurts", self.hurts);
        field("chitters", self.chitters);
        field("specials", self.specials);
        field("special", self.special);
    }
    [[nodiscard]] bool operator==(const Monster&) const = default;
};

}  // namespace retreat::modules_monsters
