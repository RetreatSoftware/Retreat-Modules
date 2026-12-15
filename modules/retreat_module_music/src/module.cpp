#include "retreat_module_music/module.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <string>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "systems.hpp"

namespace retreat::modules_music {

const gameplay_api::SoundCue* MusicConfig::music(MusicMood mood) const {
    const std::optional<gameplay_api::SoundCue>* cue = nullptr;
    switch (mood) {
        case MusicMood::Menu:
            cue = &menu;
            break;
        case MusicMood::Safe:
            cue = &safe;
            break;
        case MusicMood::Dungeon:
            cue = &dungeon;
            break;
        case MusicMood::Combat:
            cue = &combat;
            break;
        case MusicMood::Boss:
            cue = &boss;
            break;
    }
    return cue->has_value() ? &**cue : nullptr;
}

const gameplay_api::SoundCue* MusicConfig::ambience(MusicMood mood) const {
    const std::optional<gameplay_api::SoundCue>* cue = nullptr;
    switch (mood) {
        case MusicMood::Menu:
            return nullptr;
        case MusicMood::Safe:
            cue = &safe_ambience;
            break;
        case MusicMood::Dungeon:
        case MusicMood::Combat:
        case MusicMood::Boss:
            cue = &dungeon_ambience;
            break;
    }
    return cue->has_value() ? &**cue : nullptr;
}

std::expected<void, gameplay_api::GameplayError> MusicConfig::validate() const {
    const std::array<const std::optional<gameplay_api::SoundCue>*, 7> cues{
        &menu, &safe, &dungeon, &combat, &boss, &safe_ambience, &dungeon_ambience};
    return gameplay_api::validate_cues(cues);
}

namespace {

engine_api::CommandResult toggle_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    auto& state = world.resource<MusicState>();
    state.enabled = !state.enabled;
    return engine_api::CommandOutcome::proceed();
}

engine_api::CommandResult volume_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto volume = args.parse<float>(0, "volume");
    if (!volume) {
        return std::unexpected(volume.error());
    }
    if (!(*volume >= 0.0F && *volume <= 1.0F)) {
        return std::unexpected(
            args.failure(std::format("the volume must be from 0 to 1, got {}", engine_api::display_number(*volume))));
    }
    world.resource<MusicState>().volume = *volume;
    return engine_api::CommandOutcome::proceed();
}

engine_api::CommandResult assert_music_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto word = args.parse<std::string>(0, "mood");
    if (!word) {
        return std::unexpected(word.error());
    }
    std::string words;
    bool known = false;
    for (const MusicMood mood : all_moods) {
        words += (words.empty() ? "" : ", ") + std::string(mood_word(mood));
        known = known || mood_word(mood) == *word;
    }
    if (!known) {
        return std::unexpected(args.failure(std::format("`{}` is not a mood; one of {}", *word, words)));
    }
    const MusicMood mood = world.resource<MusicState>().mood.mood;
    if (mood_word(mood) != *word) {
        return std::unexpected(args.failure(std::format("the music is `{}`, not `{}`", mood_word(mood), *word)));
    }
    return engine_api::CommandOutcome::proceed();
}

}  // namespace

void install_music(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    engine_api::World& world = app.world();
    world.init_resource<MusicState>();
    world.init_resource<engine_api::NetReplaying>();
    if (const auto valid = world.init_resource<MusicConfig>().validate(); !valid) {
        throw engine_api::FatalError("invalid MusicConfig: " + valid.error().message);
    }
    engine_api::register_command(app, "music.toggle", "music.toggle", &toggle_command);
    engine_api::register_command(app, "music.volume", "music.volume <0..1>", &volume_command);
    engine_api::register_command(app, "assert.music", "assert.music <menu|safe|dungeon|combat|boss>",
                                 &assert_music_command);
    engine_api::register_action(
        app, {.id = "music_toggle", .command_line = "music.toggle", .default_keys = {engine_api::InputKey::M}});
    app.add_system(
        engine_api::Schedule::FixedUpdate,
        engine_api::system_desc("music.play_music", &play_music, {std::string(gameplay_api::gameplay_respawned_set)}));
}

}  // namespace retreat::modules_music
