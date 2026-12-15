// This machine's launcher buttons, turned into command lines (port of input.rs).
#include <format>
#include <optional>

#include "internal.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_module_projectile_launcher/config.hpp"
#include "retreat_module_projectile_launcher/state.hpp"

namespace retreat::modules_projectile_launcher {

void send_input(engine_api::World& world) {
    // A replay runs the recorded inputs; this tick's buttons are not new.
    if (world.resource<engine_api::NetReplaying>().replaying) {
        return;
    }
    const weapon_kit::Trigger trigger{.kind = gameplay_api::WeaponKind::Launcher,
                                      .fire_action = "launcher_fire",
                                      .reload_action = "launcher_reload",
                                      .range = world.resource<LauncherConfig>().aim_range};
    const auto cooldown = [](engine_api::World& tick, engine_api::Entity character) -> std::optional<std::uint32_t> {
        const auto* launcher = tick.try_get<const LauncherState>(character);
        return launcher != nullptr ? std::optional(launcher->cooldown_ticks) : std::nullopt;
    };
    const auto order = weapon_kit::pull_trigger(world, trigger, cooldown, world.resource<LauncherTrigger>().memory);
    if (!order) {
        return;
    }
    if (order->kind == weapon_kit::TriggerOrder::Kind::Reload) {
        gameplay_api::issue(world, "launcher.reload");
        return;
    }
    gameplay_api::issue(world, std::format("launcher.fire {} {}", engine_api::display_number(order->aim.yaw),
                                           engine_api::display_number(order->aim.pitch)));
}

}  // namespace retreat::modules_projectile_launcher
