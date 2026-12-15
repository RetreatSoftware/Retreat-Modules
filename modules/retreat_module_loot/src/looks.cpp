// How pickups look, on every machine (port of looks.rs). Render only: derived from the synced state.
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_module_loot/config.hpp"
#include "retreat_module_loot/state.hpp"

namespace retreat::modules_loot {

namespace {

constexpr float glow = 0.6F;

}  // namespace

void dress_pickups(engine_api::World& world) {
    const auto& config = world.resource<LootConfig>();
    std::vector<engine_api::Entity> pickups;
    world.for_each_named_in_name_order<const Pickup>([&](engine_api::Entity entity, const Pickup&) {
        if (!world.has<engine_api::RetiredEntity>(entity)) {
            pickups.push_back(entity);
        }
    });
    for (const engine_api::Entity entity : pickups) {
        const auto& pickup = world.get<Pickup>(entity);
        const PickupLook* look = &config.drop_look;
        if (pickup.origin.kind == PickupOrigin::Kind::Spot) {
            const PickupKind* kind = config.kind(pickup.origin.spot_kind);
            look = kind != nullptr ? &kind->look : nullptr;
        }
        if (look == nullptr) {
            continue;
        }
        const bool there = pickup.is_there();
        const auto* drawn = world.try_get<const engine_api::BoxVisual>(entity);
        if (drawn == nullptr || drawn->size != look->size || drawn->color != look->color || drawn->glow != glow) {
            world.add<engine_api::BoxVisual>(
                entity, engine_api::BoxVisual{.size = look->size, .color = look->color, .glow = glow});
            world.add<engine_api::VisualMotion>(entity, config.motion);
        }
        if (there && world.has<engine_api::HideVisuals>(entity)) {
            world.remove<engine_api::HideVisuals>(entity);
        } else if (!there && !world.has<engine_api::HideVisuals>(entity)) {
            world.add<engine_api::HideVisuals>(entity);
        }
    }
}

}  // namespace retreat::modules_loot
