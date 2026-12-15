// How rockets look on each machine (port of looks.rs). Render only; safe to run again on a re-added rocket.
#include "internal.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/render_smoothing.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_module_projectile_launcher/config.hpp"
#include "retreat_module_projectile_launcher/state.hpp"

namespace retreat::modules_projectile_launcher {

// The own rocket is drawn at the predicted present, others in the server's past (like their shooters).
void dress_rockets(engine_api::World& world) {
    const engine_api::NetLocalClient client = world.resource<engine_api::NetLocalClient>();
    const auto local = gameplay_api::local_player_id(client, world.resource<gameplay_api::SoloPlayer>());
    const float radius = world.resource<LauncherConfig>().rocket_radius;
    world.for_each_named_in_name_order<const Rocket>([&](engine_api::Entity entity, const Rocket& rocket_ref) {
        const Rocket rocket = rocket_ref;
        const bool others = client.client_id.has_value() && local != rocket.owner;
        if (!world.has<engine_api::SphereVisual>(entity)) {
            world.add<engine_api::SphereVisual>(
                entity, engine_api::SphereVisual{.radius = radius, .color = {1.0F, 0.35F, 0.05F}, .glow = 2.0F});
            if (others) {
                world.add<engine_api::RemoteInterpolation>(entity);
            } else {
                world.add<engine_api::RenderSmoothing>(entity);
            }
        }
        // The own rocket vanishes into its explosion; the engine hides another's when the view passes its end.
        if (!others) {
            if (rocket.exploded > 0 && !world.has<engine_api::HideVisuals>(entity)) {
                world.add<engine_api::HideVisuals>(entity);
            } else if (rocket.exploded == 0 && world.has<engine_api::HideVisuals>(entity)) {
                world.remove<engine_api::HideVisuals>(entity);
            }
        }
    });
}

}  // namespace retreat::modules_projectile_launcher
