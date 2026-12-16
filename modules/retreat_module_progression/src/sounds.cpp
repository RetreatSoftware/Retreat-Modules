// A level up, heard by its player only and the same everywhere (none: a UI sound; crawler phase 6). Derived from the
// synced CharacterProgress::level of this machine's body, so a replay never repeats it (ids `level/<body>/<level>`).
// Keyed by body: a new character's body is a new first sight, so logging in at a saved level is silent.
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <string>

#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/progression.hpp"
#include "retreat_module_progression/config.hpp"
#include "systems.hpp"

namespace retreat::modules_progression {

namespace {

// The highest level this machine saw a body at, by the body's handle and name (a reused slot is a new body). Kept for
// a body that is not seen for a while, as Rust's `Local` map did: forgetting it would make its next level up silent.
struct SeenLevel {
    std::string name;
    std::uint32_t level = 0;
};

// NOLINTNEXTLINE(bugprone-exception-escape): the implicit move of std::map may allocate
struct HeardLevels {
    std::map<std::uint32_t, SeenLevel> by_body;
};

}  // namespace

// Plays when this machine's body passes the highest level this machine saw it at. The first sight is silent.
void play_level_sounds(engine_api::World& world) {
    const ProgressionConfig config = world.resource<ProgressionConfig>();
    const auto local = gameplay_api::local_player_id(world.resource<engine_api::NetLocalClient>(),
                                                     world.resource<gameplay_api::SoloPlayer>());
    auto& heard = world.init_resource<HeardLevels>().by_body;
    // A dead body's handle can be reused later (12 version bits), so its memory goes with it.
    std::erase_if(heard, [&](const auto& entry) { return !world.is_alive(engine_api::Entity{.bits = entry.first}); });
    world.for_each_named_in_name_order<const gameplay_api::PlayerId, const gameplay_api::CharacterProgress>(
        [&](engine_api::Entity entity, const gameplay_api::PlayerId& player,
            const gameplay_api::CharacterProgress& progress) {
            if (world.has<engine_api::RetiredEntity>(entity) || !local || !(player == *local)) {
                return;
            }
            const std::string name(world.name_of(entity).value_or(""));
            const auto found = heard.find(entity.bits);
            if (found == heard.end() || found->second.name != name) {
                heard[entity.bits] = SeenLevel{.name = name, .level = progress.level};
                return;
            }
            std::uint32_t highest = found->second.level;
            if (progress.level > highest) {
                highest = progress.level;
                if (config.level_up_sound) {
                    world.resource<engine_api::SoundEvents>().play(
                        config.level_up_sound->event(std::format("level/{}/{}", name, progress.level), std::nullopt,
                                                     engine_api::EffectTime::Present));
                }
            }
            found->second.level = highest;
        });
}

}  // namespace retreat::modules_progression
