// The end of a match and the start of the next, heard by everyone.
#include "sounds.hpp"

#include <optional>
#include <string>

#include "internal.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_module_match/match_number.hpp"

namespace retreat::modules_match {

// Plays when the match or its phase changes from what this machine saw last. The first sight is silent (a player may
// join in the middle).
void play_match_sounds(engine_api::World& world) {
    const std::optional<engine_api::Entity> entity = find_match(world);
    if (!entity.has_value()) {
        return;
    }
    const bool finished = !world.get<gameplay_api::MatchState>(*entity).allows_combat();
    const SeenMatch now{.number = world.get<MatchNumber>(*entity).value, .finished = finished};
    std::optional<SeenMatch>& seen = world.resource<MatchSoundMemory>().seen;
    const std::optional<SeenMatch> before = seen;
    seen = now;
    if (!before.has_value() || *before == now) {
        return;
    }
    const MatchConfig& config = world.resource<MatchConfig>();
    const std::optional<gameplay_api::SoundCue>& cue = finished ? config.end_sound : config.start_sound;
    if (cue.has_value()) {
        const std::string id = "match/" + std::to_string(now.number) + (finished ? "/end" : "/start");
        world.resource<engine_api::SoundEvents>().play(cue->event(id, std::nullopt, engine_api::EffectTime::Present));
    }
}

}  // namespace retreat::modules_match
