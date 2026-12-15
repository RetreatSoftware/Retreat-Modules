// Swings, heard from the swinger (crawler phase 6; port of `sounds.rs`). Derived from the synced swing count in
// MeleeState: this machine predicts its own and learns of the others' when their state arrives, so a replay or a
// correction never repeats a swing (ids `swing/<body>/<count>`).
#include <format>
#include <string>

#include "internal.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/sound.hpp"
#include "retreat_module_melee/config.hpp"

namespace retreat::modules_melee {

// Plays when a body's swing count passes the highest this machine saw. The first sight is silent (it may be old).
void play_swing_sounds(engine_api::World& world) {
    const auto& config = world.resource<const MeleeConfig>();
    const auto client = world.resource<const engine_api::NetLocalClient>();
    auto& heard = world.resource<MeleeSoundsSeen>().swings;
    auto& sounds = world.resource<engine_api::SoundEvents>();
    world.for_each_named_in_name_order<const gameplay_api::PlayerId, const MeleeState>(
        [&](engine_api::Entity entity, const gameplay_api::PlayerId& player, const MeleeState& state) {
            if (world.has<engine_api::RetiredEntity>(entity)) {
                return;
            }
            const std::string name(*world.name_of(entity));
            const auto found = heard.find(name);
            if (found == heard.end() || found->second.first != entity) {
                heard.insert_or_assign(name, std::pair{entity, state.swings});
                return;
            }
            if (state.swings <= found->second.second) {
                return;
            }
            found->second.second = state.swings;
            if (config.swing_sound.has_value()) {
                sounds.play(config.swing_sound->event(std::format("swing/{}/{}", name, state.swings), state.last_origin,
                                                      gameplay_api::event_time(client, player)));
            }
        });
}

}  // namespace retreat::modules_melee
