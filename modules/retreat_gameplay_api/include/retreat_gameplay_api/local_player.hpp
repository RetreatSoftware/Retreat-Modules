// Which player is controlled and watched on this machine (port of `local_player.rs`).
#pragma once

#include <optional>

#include "retreat_engine_api/net.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::gameplay_api {

// The local player of a game without a network. Empty on a server and on a network client (a client's own player is
// its client id). A resource, not shared state: it describes this machine.
struct SoloPlayer {
    std::optional<PlayerId> player;
};

// This machine's player: the network client's own, otherwise the solo player. A server has none.
[[nodiscard]] inline std::optional<PlayerId> local_player_id(const engine_api::NetLocalClient& client,
                                                             const SoloPlayer& solo) {
    return client.client_id.has_value() ? std::optional(PlayerId{.value = *client.client_id}) : solo.player;
}

}  // namespace retreat::gameplay_api
