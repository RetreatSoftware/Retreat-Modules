// Each tick: reads this machine's situation, picks the mood and fades the loops (port of loops.rs).
#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/fighting.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_music/module.hpp"
#include "systems.hpp"

namespace retreat::modules_music {

namespace {

// A music or ambience loop: its cue and how far it has faded in (0 to 1).
struct Loop {
    gameplay_api::SoundCue cue;
    float level = 0.0F;
};

// `music/city` for `sounds/music/city.wav`.
[[nodiscard]] std::string loop_name(const std::string& layer, const gameplay_api::SoundCue& cue) {
    const std::size_t slash = cue.path.rfind('/');
    const std::string file = slash == std::string::npos ? cue.path : cue.path.substr(slash + 1);
    const std::string stem = file.substr(0, file.find('.'));
    return layer + "/" + stem;
}

[[nodiscard]] Situation situation(engine_api::World& world, float combat_radius) {
    const auto* solo = world.try_resource<gameplay_api::SoloPlayer>();
    const auto player = gameplay_api::local_player_id(world.resource<engine_api::NetLocalClient>(),
                                                      solo != nullptr ? *solo : gameplay_api::SoloPlayer{});
    const auto playing = player ? gameplay_api::playing_body(world, *player) : std::nullopt;
    if (!playing) {
        return Situation::no_character();
    }
    bool safe = true;
    if (const auto* in_area = world.try_get<const gameplay_api::InArea>(playing->entity)) {
        if (const auto* areas = world.try_resource<gameplay_api::MapAreas>()) {
            if (const gameplay_api::Area* area = areas->get(in_area->area.value)) {
                safe = area->rules.safe;
            }
        }
    }
    if (safe) {
        return Situation::safe_area();
    }
    const auto* at = world.try_get<const engine_api::Transform>(playing->entity);
    if (at == nullptr) {
        return Situation::danger(std::nullopt);
    }
    const auto here = at->translation;
    std::optional<bool> fight;
    // `true` (a boss) wins over `false`.
    world.for_each_unordered<const gameplay_api::Fighting, const engine_api::Transform>(
        [&](engine_api::Entity entity, const gameplay_api::Fighting& fighting, const engine_api::Transform& there) {
            if (world.has<engine_api::RetiredEntity>(entity)) {
                return;
            }
            const float dx = there.translation.x - here.x;
            const float dy = there.translation.y - here.y;
            const float dz = there.translation.z - here.z;
            if (dx * dx + dy * dy + dz * dz <= combat_radius * combat_radius) {
                fight = fight.value_or(false) || fighting.boss_music;
            }
        });
    return Situation::danger(fight);
}

}  // namespace

void play_music(engine_api::World& world) {
    if (world.resource<engine_api::NetReplaying>().replaying) {
        return;
    }
    const MusicConfig config = world.resource<MusicConfig>();
    const engine_api::DurationNs timestep = world.resource<engine_api::FixedTime>().timestep_ns();
    const Situation now = situation(world, config.combat_radius);
    const std::uint32_t hold = gameplay_api::ticks_from_seconds(config.hold_seconds, timestep);
    MusicState state = world.resource<MusicState>();
    state.mood = next_mood(state.mood, now, hold);
    world.resource<MusicState>() = state;

    std::vector<std::pair<std::string, gameplay_api::SoundCue>> wanted;
    if (const auto* cue = config.music(state.mood.mood)) {
        wanted.emplace_back(loop_name("music", *cue), *cue);
    }
    if (const auto* cue = config.ambience(state.mood.mood)) {
        wanted.emplace_back(loop_name("ambience", *cue), *cue);
    }
    const float step =
        1.0F / static_cast<float>(std::max(gameplay_api::ticks_from_seconds(config.fade_seconds, timestep), 1U));
    const float volume = state.enabled ? state.volume : 0.0F;

    std::vector<engine_api::Entity> finished;
    std::vector<std::string> names;
    world.for_each_named_in_name_order<Loop, engine_api::SoundPlayback>([&](engine_api::Entity entity, Loop& fading,
                                                                            engine_api::SoundPlayback& sound) {
        const std::string name(world.name_of(entity).value_or(""));
        const bool is_wanted = std::ranges::any_of(wanted, [&name](const auto& each) { return each.first == name; });
        fading.level = fade_towards(fading.level, is_wanted ? 1.0F : 0.0F, step);
        // Written every tick even when unchanged: the engine applies a volume to the audio sink when it changes,
        // and the sink may appear only after a slow load.
        sound.volume = fading.cue.volume * fading.level * volume;
        if (fading.level <= 0.0F && !is_wanted) {
            finished.push_back(entity);
        }
        names.push_back(name);
    });
    for (const engine_api::Entity entity : finished) {
        static_cast<void>(world.despawn(entity));
    }
    for (auto& [name, cue] : wanted) {
        if (std::ranges::find(names, name) != names.end()) {
            continue;
        }
        engine_api::SoundPlayback sound = engine_api::SoundPlayback::effect(cue.path);
        sound.volume = 0.0F;
        sound.looping = true;
        const auto entity = world.spawn_named(name);
        if (!entity) {
            continue;
        }
        world.add<Loop>(*entity, Loop{.cue = cue, .level = 0.0F});
        world.add<engine_api::SoundPlayback>(*entity, std::move(sound));
    }
}

}  // namespace retreat::modules_music
