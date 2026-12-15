// Where a character can enter a dungeon from: the map's static city portals (EntryPortalSpots) and the open gates (the
// contract's EntryGate, from the `gates` module; GDD section 3). Both are the same "city portal" to this module: stand
// in its reach, channel, arrive at the dungeon's entrance.
#include <algorithm>
#include <string>

#include "internal.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_gameplay_api/gate.hpp"

namespace retreat::modules_entry_portals {

std::vector<gameplay_api::EntryPortalSpot> entry_places(engine_api::World& world) {
    auto places = world.resource<const gameplay_api::EntryPortalSpots>().spots;
    std::vector<gameplay_api::EntryPortalSpot> gates;
    world.for_each_named_in_name_order<const engine_api::NetPose, const gameplay_api::EntryGate>(
        [&](engine_api::Entity entity, const engine_api::NetPose& pose, const gameplay_api::EntryGate& gate) {
            if (world.has<engine_api::RetiredEntity>(entity) || world.has<engine_api::RemoveNetEntity>(entity)) {
                return;
            }
            gates.push_back({.name = std::string(world.name_of(entity).value_or("")),
                             .position = pose.translation,
                             .radius = gate.reach,
                             .dungeon = gate.dungeon});
        });
    places.insert(places.end(), gates.begin(), gates.end());
    return places;
}

std::optional<gameplay_api::EntryPortalSpot> entry_place_near(engine_api::World& world, gameplay_api::Vec3 feet) {
    const gameplay_api::EntryPortalSpots spots{.spots = entry_places(world)};
    const auto* near = spots.near(feet);
    if (near == nullptr) {
        return std::nullopt;
    }
    return *near;
}

}  // namespace retreat::modules_entry_portals
