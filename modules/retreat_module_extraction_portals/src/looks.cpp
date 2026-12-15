// How portals look and when the "Extraction" panel shows. Render only.
#include <cmath>
#include <string>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::modules_extraction_portals {

namespace api = engine_api;

// A portal: a tall green gate that turns slowly.
void dress_portals(api::World& world) {
    std::vector<api::Entity> fresh;
    world.for_each_unordered<const ExtractionPortal>([&](api::Entity entity, const ExtractionPortal&) {
        if (!world.has<PortalDressed>(entity)) {
            fresh.push_back(entity);
        }
    });
    for (const auto entity : fresh) {
        world.add<PortalDressed>(entity);
        // Centered on the floor at the spot: twice as tall as what shows.
        world.add<api::BoxVisual>(
            entity, api::BoxVisual{.size = {1.4F, 5.2F, 0.3F}, .color = {0.25F, 1.0F, 0.45F}, .glow = 1.5F});
        world.add<api::VisualMotion>(entity, api::VisualMotion{.turn = 1.0F, .bob_height = 0.0F, .bob_seconds = 1.0F});
    }
}

// The "Extraction" panel shows while this machine's character stands in an open portal's reach.
void show_panel(api::World& world) {
    const auto player = gameplay_api::local_player_id(world.resource<const api::NetLocalClient>(),
                                                      world.resource<const gameplay_api::SoloPlayer>());
    const auto size = world.resource<const gameplay_api::CharacterSize>();
    bool near = false;
    if (player) {
        if (const auto playing = gameplay_api::playing_body(world, *player)) {
            if (const auto* transform = world.try_get<const api::Transform>(playing->entity)) {
                const auto feet = size.feet(transform->translation);
                world.for_each_unordered<const ExtractionPortal, const api::NetPose>(
                    [&](api::Entity entity, const ExtractionPortal& portal, const api::NetPose& pose) {
                        if (world.has<api::RetiredEntity>(entity) || world.has<api::RemoveNetEntity>(entity)) {
                            return;
                        }
                        const float dx = pose.translation.x - feet.x;
                        const float dz = pose.translation.z - feet.z;
                        if (std::sqrt(dx * dx + dz * dz) <= portal.reach) {
                            near = true;
                        }
                    });
            }
        }
    }
    auto& panels = world.resource<api::UiPanels>();
    if (panels.is_visible(extraction_panel) != near) {
        if (const auto shown = panels.set_visible(extraction_panel, near); !shown) {
            throw api::FatalError("extraction_portals: the panel `" + std::string(extraction_panel) +
                                  "` is not registered");
        }
    }
}

}  // namespace retreat::modules_extraction_portals
