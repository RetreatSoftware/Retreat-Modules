#include "retreat_module_music/mood.hpp"

#include <algorithm>

namespace retreat::modules_music {

std::string_view mood_word(MusicMood mood) {
    switch (mood) {
        case MusicMood::Menu:
            return "menu";
        case MusicMood::Safe:
            return "safe";
        case MusicMood::Dungeon:
            return "dungeon";
        case MusicMood::Combat:
            return "combat";
        case MusicMood::Boss:
            return "boss";
    }
    return "menu";
}

MoodState next_mood(MoodState before, Situation situation, std::uint32_t hold_ticks) {
    const auto settled = [](MusicMood mood) { return MoodState{.mood = mood, .calm_ticks = 0}; };
    MusicMood wanted = MusicMood::Dungeon;
    switch (situation.kind) {
        case Situation::Kind::NoCharacter:
            return settled(MusicMood::Menu);
        case Situation::Kind::SafeArea:
            return settled(MusicMood::Safe);
        case Situation::Kind::Danger:
            if (situation.fight) {
                wanted = *situation.fight ? MusicMood::Boss : MusicMood::Combat;
            }
            break;
    }
    const bool in_a_fight = before.mood >= MusicMood::Combat;
    if (!in_a_fight || wanted >= before.mood || before.calm_ticks + 1 >= hold_ticks) {
        return settled(wanted);
    }
    return MoodState{.mood = before.mood, .calm_ticks = before.calm_ticks + 1};
}

bool within_radius(coresdk_math::Vec3 here, coresdk_math::Vec3 there, float radius) {
    return coresdk_math::length(there - here) <= radius;
}

float fade_towards(float level, float target, float step) {
    if (level < target) {
        return std::min(level + step, target);
    }
    return std::max(level - step, target);
}

}  // namespace retreat::modules_music
