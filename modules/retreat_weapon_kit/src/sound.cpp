#include "retreat_weapon_kit/sound.hpp"

#include <format>

namespace retreat::weapon_kit {

void play_reload(engine_api::SoundEvents& events, const gameplay_api::SoundCue* cue, gameplay_api::PlayerId player,
                 const gameplay_api::WeaponStatus& weapon, std::uint32_t shots) {
    if (cue == nullptr || weapon.reload_ticks_left == 0) {
        return;
    }
    const char* kind = weapon.kind == gameplay_api::WeaponKind::Rifle ? "rifle" : "launcher";
    events.play(cue->event(std::format("{}/{}/reload/{}", kind, player.value, shots), std::nullopt,
                           engine_api::EffectTime::Present));
}

}  // namespace retreat::weapon_kit
