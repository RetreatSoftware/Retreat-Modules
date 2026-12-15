// Bow shots and staff bolts, heard from the shooter (crawler phase 6; port of `sounds.rs`). Derived from the synced
// counts in RangedState (`shots`, and `bolts` among them): this machine predicts its own and learns of the others' when
// their state arrives, so a replay never repeats a shot (ids `bow/<body>/<shot>`, `bolt/<body>/<shot>`).
#include <algorithm>
#include <format>
#include <string>

#include "internal.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/sound.hpp"
#include "retreat_module_ranged/config.hpp"

namespace retreat::modules_ranged {

// Plays when a body's shot count passes the highest this machine saw: a bolt when the bolt count rose with it, else an
// arrow. The first sight is silent (it may be old).
void play_shot_sounds(engine_api::World& world) {
    const auto& config = world.resource<const RangedConfig>();
    const auto client = world.resource<const engine_api::NetLocalClient>();
    auto& heard = world.resource<RangedSoundsSeen>().counts;
    auto& sounds = world.resource<engine_api::SoundEvents>();
    world.for_each_named_in_name_order<const gameplay_api::PlayerId, const RangedState, const engine_api::Transform>(
        [&](engine_api::Entity entity, const gameplay_api::PlayerId& player, const RangedState& state,
            const engine_api::Transform& transform) {
            if (world.has<engine_api::RetiredEntity>(entity)) {
                return;
            }
            const std::string name(*world.name_of(entity));
            const std::pair<std::uint32_t, std::uint32_t> now{state.shots, state.bolts};
            const auto found = heard.find(name);
            if (found == heard.end() || found->second.first != entity) {
                heard.insert_or_assign(name, std::pair{entity, now});
                return;
            }
            const auto before = found->second.second;
            if (now.first <= before.first) {
                return;
            }
            found->second.second = {now.first, std::max(now.second, before.second)};
            const bool bolt = now.second > before.second;
            const auto& cue = bolt ? config.bolt_sound : config.bow_sound;
            if (cue.has_value()) {
                sounds.play(cue->event(std::format("{}/{}/{}", bolt ? "bolt" : "bow", name, now.first),
                                       transform.translation, gameplay_api::event_time(client, player)));
            }
        });
}

}  // namespace retreat::modules_ranged
