#include "retreat_gameplay_api/kill_log.hpp"

namespace retreat::gameplay_api {

void KillLog::push(PlayerId victim, std::optional<PlayerId> killer) {
    entries_.push_back(KillEntry{.number = next_, .victim = victim, .killer = killer});
    ++next_;
    if (entries_.size() > max_players) {
        entries_.erase(entries_.begin());
    }
}

}  // namespace retreat::gameplay_api
