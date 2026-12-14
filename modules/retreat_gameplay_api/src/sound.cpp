#include "retreat_gameplay_api/sound.hpp"

#include <format>
#include <utility>

#include "retreat_engine_api/number_text.hpp"

namespace retreat::gameplay_api {

std::expected<void, GameplayError> SoundCue::validate() const {
    engine_api::SoundPlayback playback = engine_api::SoundPlayback::effect(path);
    playback.volume = volume;
    const auto checked = playback.validate();
    if (!checked) {
        return std::unexpected(invalid_data(std::format("sound `{}`: {} (at most {})", path, checked.error().message,
                                                        engine_api::display_number(engine_api::max_sound_volume))));
    }
    return {};
}

engine_api::SoundEvent SoundCue::event(std::string id, std::optional<Vec3> at, engine_api::EffectTime time) const {
    std::optional<engine_api::SoundPosition> position;
    if (at.has_value()) {
        position = engine_api::SoundPosition{.position = *at, .reach = engine_api::default_sound_reach};
    }
    return engine_api::SoundEvent{.id = std::move(id), .path = path, .volume = volume, .at = position, .time = time};
}

std::expected<void, GameplayError> validate_cues(std::span<const std::optional<SoundCue>* const> cues) {
    for (const std::optional<SoundCue>* cue : cues) {
        if (cue->has_value()) {
            if (auto checked = (*cue)->validate(); !checked) {
                return checked;
            }
        }
    }
    return {};
}

engine_api::EffectTime event_time(const engine_api::NetLocalClient& client, PlayerId owner) {
    const bool remote = client.client_id.has_value() && *client.client_id != owner.value;
    return remote ? engine_api::EffectTime::RemoteView : engine_api::EffectTime::Present;
}

}  // namespace retreat::gameplay_api
