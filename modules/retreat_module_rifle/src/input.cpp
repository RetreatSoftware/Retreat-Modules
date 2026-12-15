// This machine's rifle buttons, turned into command lines (port of input.rs).
#include <array>
#include <charconv>
#include <format>
#include <string>

#include "internal.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_module_rifle/config.hpp"

namespace retreat::modules_rifle {

namespace {

// Rust's `{}` of an f64 (the view tick): shortest round-trip digits, never an exponent.
std::string tick_text(double value) {
    std::array<char, 400> text{};
    const auto result = std::to_chars(text.data(), text.data() + text.size(), value, std::chars_format::fixed);
    return {text.data(), result.ptr};
}

}  // namespace

void send_input(engine_api::World& world) {
    // A replay runs the recorded inputs; this tick's buttons are not new.
    if (world.resource<engine_api::NetReplaying>().replaying) {
        return;
    }
    const weapon_kit::Trigger trigger{.kind = gameplay_api::WeaponKind::Rifle,
                                      .fire_action = "rifle_fire",
                                      .reload_action = "rifle_reload",
                                      .range = world.resource<RifleConfig>().range};
    const auto cooldown = [](engine_api::World& tick, engine_api::Entity character) -> std::optional<std::uint32_t> {
        const auto* rifle = tick.try_get<const RifleState>(character);
        return rifle != nullptr ? std::optional(rifle->cooldown_ticks) : std::nullopt;
    };
    auto& memory = world.resource<RifleTrigger>().memory;
    const auto order = weapon_kit::pull_trigger(world, trigger, cooldown, memory);
    if (!order) {
        return;
    }
    if (order->kind == weapon_kit::TriggerOrder::Kind::Reload) {
        gameplay_api::issue(world, "rifle.reload");
        return;
    }
    gameplay_api::issue(world, std::format("rifle.fire {} {} {}", engine_api::display_number(order->aim.yaw),
                                           engine_api::display_number(order->aim.pitch), tick_text(order->view_tick)));
}

}  // namespace retreat::modules_rifle
