// A new chat line, heard by the player whose log it reaches, the same everywhere. Derived from the synced, private
// `ChatLog` of this machine's character: each line's serial is its id (`chat/<character>/<serial>`), so a replay or a
// correction never repeats it. The player's own lines are silent; lines from others and `[System]` lines sound. Several
// new lines in one tick sound once. The log is made together with its first line, so "no log yet" counts as nothing
// heard (serial 0); a log that already exists the first time a character is seen here (a rejoin) is the baseline and
// stays silent.
#include <algorithm>
#include <format>
#include <ranges>
#include <string>

#include "internal.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"

namespace retreat::modules_chat::detail {

namespace api = engine_api;

namespace {

// Whether `line` in the log of the character called `own_name` is one it wrote itself.
[[nodiscard]] bool is_own_line(const ChatLine& line, const std::string& own_name) {
    return line.outgoing || (line.channel != ChatChannel::System && line.name == own_name);
}

}  // namespace

void play_chat_sounds(api::World& world) {
    const auto player = gameplay_api::local_player_id(world.resource<api::NetLocalClient>(),
                                                      world.resource<gameplay_api::SoloPlayer>());
    if (!player) {
        return;
    }
    const auto playing = gameplay_api::playing_body(world, *player);
    const auto log = own_log(world);
    if (!playing || !log) {
        return;
    }
    const std::string& id = playing->character.id.value;
    const std::uint32_t newest = *log && !(*log)->lines.empty() ? (*log)->lines.back().serial : 0;
    ChatHeard& heard = world.resource<ChatHeard>();
    const auto found = heard.newest.find(id);
    if (found == heard.newest.end()) {
        heard.newest.emplace(id, newest);
        return;
    }
    const std::uint32_t before = found->second;
    // No log (yet, or again after a logout: logs go with their character): the next log starts from nothing heard.
    found->second = *log ? std::max(newest, before) : 0;
    const auto& cue = world.resource<ChatConfig>().line_sound;
    if (!*log || !cue) {
        return;
    }
    for (const ChatLine& line : std::views::reverse((*log)->lines)) {
        if (line.serial > before && !is_own_line(line, playing->character.name)) {
            world.resource<api::SoundEvents>().play(
                cue->event(std::format("chat/{}/{}", id, line.serial), std::nullopt, api::EffectTime::Present));
            return;
        }
    }
}

}  // namespace retreat::modules_chat::detail
