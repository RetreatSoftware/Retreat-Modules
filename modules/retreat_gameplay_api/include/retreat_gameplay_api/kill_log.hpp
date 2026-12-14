// Who killed whom lately, as shared state (port of `kill_log.rs`): messages of the server do not reach clients.
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::gameplay_api {

// One death.
struct KillEntry {
    // Counts up over the whole session, so a reader knows which entries are new.
    std::uint32_t number = 0;
    PlayerId victim;
    // Empty for the world, equal to `victim` for a self-kill.
    std::optional<PlayerId> killer;

    static void net_fields(auto& self, auto&& field) {
        field("number", self.number);
        field("victim", self.victim);
        field("killer", self.killer);
    }
    [[nodiscard]] bool operator==(const KillEntry&) const = default;
};

// The latest deaths of the running match, oldest first: a component of the match entity. Owned by the match module;
// others only read it. It keeps max_players entries, so every player can die in one tick without a death being dropped
// before anyone saw it.
class KillLog {
public:
    void push(PlayerId victim, std::optional<PlayerId> killer);
    // Forgets the deaths; the numbers go on.
    void clear() {
        entries_.clear();
    }
    // The number the next death gets.
    [[nodiscard]] std::uint32_t next_number() const {
        return next_;
    }
    [[nodiscard]] const std::vector<KillEntry>& entries() const {
        return entries_;
    }

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.kill_log"};
    static void net_fields(auto& self, auto&& field) {
        field("next", self.next_);
        field("entries", self.entries_);
    }
    [[nodiscard]] bool operator==(const KillLog&) const = default;

private:
    std::uint32_t next_ = 0;
    std::vector<KillEntry> entries_;
};

}  // namespace retreat::gameplay_api
