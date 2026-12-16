// A finished trade, heard by each of the two players, the same everywhere (a UI sound; crawler phase 6; port of
// `sounds.rs`). The swap is decided where the game is decided, so each player hears it from the synced, private
// TradeState::trades_done of its own character (ids `trade/<character>/<count>`), so a replay never repeats it. A new
// session's state (after a logout and login) starts at 0 and is a new first sight, which is silent.
#include <format>
#include <optional>
#include <string>

#include "internal.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_gameplay_api/local_player.hpp"

namespace retreat::modules_direct_trade {

namespace api = engine_api;

void play_trade_sounds(api::World& world) {
    const auto local = gameplay_api::local_player_id(world.resource<api::NetLocalClient>(),
                                                     world.resource<gameplay_api::SoloPlayer>());
    if (!local) {
        return;
    }
    const auto playing = gameplay_api::playing_body(world, *local);
    if (!playing) {
        return;
    }
    const auto entity = gameplay_api::named_entity(world, trade_state_name(playing->character.id));
    if (!entity) {
        return;
    }
    const auto* state = world.try_get<const TradeState>(*entity);
    if (state == nullptr) {
        return;
    }
    const std::uint32_t done = state->trades_done;
    const auto* heard = world.try_get<const TradesHeard>(*entity);
    if (heard == nullptr) {
        world.add<TradesHeard>(*entity, TradesHeard{.done = done});
        return;
    }
    if (done <= heard->done) {
        return;
    }
    world.get<TradesHeard>(*entity).done = done;
    const auto& cue = world.resource<DirectTradeConfig>().done_sound;
    if (cue) {
        world.resource<api::SoundEvents>().play(cue->event(
            std::format("trade/{}/{}", playing->character.id.value, done), std::nullopt, api::EffectTime::Present));
    }
}

}  // namespace retreat::modules_direct_trade
