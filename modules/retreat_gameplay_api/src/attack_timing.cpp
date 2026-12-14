#include "retreat_gameplay_api/attack_timing.hpp"

#include <array>
#include <cmath>
#include <format>
#include <string_view>

#include "retreat_engine_api/number_text.hpp"
#include "retreat_gameplay_api/time.hpp"

namespace retreat::gameplay_api {

float AttackTiming::fraction(std::optional<WeaponStyle> style) const {
    if (!style.has_value()) {
        return bare_hands;
    }
    switch (*style) {
        case WeaponStyle::OneHanded:
            return one_handed;
        case WeaponStyle::TwoHanded:
            return two_handed;
        case WeaponStyle::Bow:
            return bow;
        case WeaponStyle::Staff:
            break;
    }
    return staff;
}

std::uint32_t AttackTiming::weapon_delay_ticks(std::optional<WeaponStyle> style, float attack_seconds,
                                               engine_api::DurationNs timestep_ns) const {
    return ticks_from_seconds(fraction(style) * attack_seconds, timestep_ns);
}

std::uint32_t AttackTiming::ability_delay_ticks(AbilityLook look, engine_api::DurationNs timestep_ns) const {
    return ticks_from_seconds(look == AbilityLook::Cast ? cast_seconds : buff_seconds, timestep_ns);
}

std::expected<void, GameplayError> AttackTiming::validate() const {
    struct Named {
        std::string_view field;
        float value = 0.0F;
    };
    const std::array<Named, 5> shares = {{{.field = "bare_hands", .value = bare_hands},
                                          {.field = "one_handed", .value = one_handed},
                                          {.field = "two_handed", .value = two_handed},
                                          {.field = "bow", .value = bow},
                                          {.field = "staff", .value = staff}}};
    for (const Named& share : shares) {
        if (!(std::isfinite(share.value) && share.value >= 0.0F && share.value < 1.0F)) {
            return std::unexpected(invalid_data(
                std::format("AttackTiming::{} must be a share from 0 to below 1 of the attack time, got {}",
                            share.field, engine_api::display_number(share.value))));
        }
    }
    const std::array<Named, 2> times = {
        {{.field = "cast_seconds", .value = cast_seconds}, {.field = "buff_seconds", .value = buff_seconds}}};
    for (const Named& time : times) {
        if (!(std::isfinite(time.value) && time.value >= 0.0F)) {
            return std::unexpected(invalid_data(std::format("AttackTiming::{} must be 0 or more seconds, got {}",
                                                            time.field, engine_api::display_number(time.value))));
        }
    }
    return {};
}

PendingHit PendingHit::starting_now(engine_api::World& world, std::uint32_t delay_ticks, float yaw, float pitch,
                                    double view_tick) {
    const engine_api::NetInputTick* input = world.try_resource<engine_api::NetInputTick>();
    const engine_api::NetCommandSender* sender = world.try_resource<engine_api::NetCommandSender>();
    PendingHit hit{.ticks_left = delay_ticks,
                   .delay_ticks = delay_ticks,
                   .yaw = yaw,
                   .pitch = pitch,
                   .view_tick = view_tick,
                   .input_tick = {},
                   .owner = {}};
    if (input != nullptr && input->tick != 0) {
        hit.input_tick = input->tick;
    }
    if (sender != nullptr) {
        hit.owner = sender->client_id;
    }
    return hit;
}

bool PendingHit::tick() {
    if (ticks_left == 0) {
        return true;
    }
    --ticks_left;
    return false;
}

double PendingHit::hit_view_tick() const {
    if (view_tick <= 0.0) {
        return 0.0;
    }
    return view_tick + static_cast<double>(delay_ticks);
}

}  // namespace retreat::gameplay_api
