// How arrows and bolts look, the readout and the crosshair (port of `looks.rs`). Render only; safe to run again on a
// re-added projectile.
#include <format>
#include <optional>
#include <string>

#include "internal.hpp"
#include "retreat_combat_kit/readout.hpp"
#include "retreat_combat_kit/who.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/render_smoothing.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_gameplay_api/projectile.hpp"
#include "retreat_module_ranged/module.hpp"

namespace retreat::modules_ranged {

// The shooter's own projectile is drawn at the predicted present, others' in the server's past.
void dress_projectiles(engine_api::World& world) {
    const RangedConfig config = world.resource<const RangedConfig>();
    const engine_api::NetLocalClient client = world.resource<const engine_api::NetLocalClient>();
    world.for_each_named_in_name_order<const gameplay_api::Projectile>(
        [&](engine_api::Entity entity, const gameplay_api::Projectile& projectile) {
            if (projectile.source != gameplay_api::ProjectileSource::Ranged) {
                return;
            }
            const bool own = !client.client_id.has_value() ||
                             (projectile.player.has_value() && projectile.player->value == *client.client_id);
            if (!world.has<engine_api::SphereVisual>(entity)) {
                if (projectile.look == gameplay_api::ProjectileLook::Arrow) {
                    world.add<engine_api::SphereVisual>(
                        entity, engine_api::SphereVisual{.radius = config.arrow_radius * 1.5F,
                                                         .color = {0.9F, 0.8F, 0.5F},
                                                         .glow = 0.5F});
                } else if (projectile.look == gameplay_api::ProjectileLook::Bolt) {
                    world.add<engine_api::SphereVisual>(
                        entity, engine_api::SphereVisual{.radius = config.bolt_radius,
                                                         .color = {0.4F, 0.6F, 1.0F},
                                                         .glow = 2.5F});
                } else {
                    return;
                }
                if (own) {
                    world.add<engine_api::RenderSmoothing>(entity);
                } else {
                    world.add<engine_api::RemoteInterpolation>(entity);
                }
            }
            if (own) {
                const bool hidden = world.has<engine_api::HideVisuals>(entity);
                if (projectile.ended > 0 && !hidden) {
                    world.add<engine_api::HideVisuals>(entity);
                } else if (projectile.ended == 0 && hidden) {
                    world.remove<engine_api::HideVisuals>(entity);
                }
            }
        });
}

void show_readout(engine_api::World& world) {
    auto body = combat_kit::local_body(world);
    if (body && !combat_kit::is_alive(world, *body)) {
        body.reset();
    }
    std::optional<std::pair<std::string, gameplay_api::WeaponProfile>> weapon;
    if (body) {
        weapon = ranged_weapon(world, *body);
    }
    std::optional<combat_kit::ReadoutLine> line;
    if (weapon) {
        const std::string cost = weapon->second.style == gameplay_api::WeaponStyle::Staff
                                     ? std::format("{} mana a bolt", weapon->second.cost)
                                     : std::format("{} stamina a shot", weapon->second.cost);
        line = combat_kit::ReadoutLine{.text = std::format("{} ({})", weapon->first, cost),
                                       .color = engine_api::SrgbColor(0.9F, 0.9F, 0.75F)};
    }
    auto& hud = world.resource<engine_api::UiHud>();
    combat_kit::set_readout(hud, ranged_widget, line);
    const bool crosshair = weapon.has_value();
    const auto* state = hud.widget(crosshair_widget);
    if (state != nullptr && state->visible != crosshair) {
        static_cast<void>(hud.set_visible(crosshair_widget, crosshair));
    }
}

}  // namespace retreat::modules_ranged
