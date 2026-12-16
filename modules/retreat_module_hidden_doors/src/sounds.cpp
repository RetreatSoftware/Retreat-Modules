// A door opening is heard at its piece when its synced `opened` count rises (id `hidden_door/<piece>/<opened>`, so a
// replay never repeats it). The first sight of a door is silent (a client arriving later does not hear old openings).
#include <format>

#include "internal.hpp"
#include "retreat_engine_api/effect_time.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/sound.hpp"

namespace retreat::modules_hidden_doors {

namespace api = engine_api;

// Every tick on every machine.
void play_open_sounds(api::World& world) {
    const auto& config = world.resource<HiddenDoorsConfig>();
    auto& heard = world.resource<HeardDoors>().opened;
    for (const auto& [piece, entry] : doors_here(world)) {
        const HiddenDoorState& state = entry.second;
        const auto before = heard.find(state.piece);
        if (before == heard.end()) {
            heard.emplace(state.piece, state.opened);
            continue;
        }
        if (state.opened <= before->second) {
            continue;
        }
        before->second = state.opened;
        const auto* pose = world.try_get<const api::NetPose>(entry.first);
        if (config.open_sound && pose != nullptr) {
            const std::string id = std::format("hidden_door/{}/{}", state.piece, state.opened);
            world.resource<api::SoundEvents>().play(
                config.open_sound->event(id, pose->translation, api::EffectTime::Present));
        }
    }
}

}  // namespace retreat::modules_hidden_doors
