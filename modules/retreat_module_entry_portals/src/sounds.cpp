// A trip through a portal (entering a dungeon, leaving by its entrance), heard where the character arrives (crawler
// phase 6): the traveller's camera is there. Trips are decided where the game is decided, so machines hear them from
// the synced PortalTrips of the body (ids `portal/<body>/<trip>`); the place is kept in the state because the body is
// only teleported in the physics step.
//
// Limit: a client that did not see the body before the trip (one in the area it arrives in: interest zones) first sees
// it with the count already risen, which is a silent first sight; so in practice the traveller (and the machine where
// the game is decided) hears it.
#include <format>
#include <string>

#include "internal.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/sound.hpp"
#include "retreat_module_entry_portals/module.hpp"

namespace retreat::modules_entry_portals {

void count_trip(engine_api::World& world, engine_api::Entity body, gameplay_api::Vec3 feet) {
    const auto* counted = world.try_get<const PortalTrips>(body);
    const std::uint32_t trips = counted != nullptr ? counted->trips : 0;
    world.add<PortalTrips>(body, PortalTrips{.trips = trips + 1, .last_arrival = feet});
}

// Where the game is decided (the contract's is_authority): every playing body starts at 0 trips, so its first trip is a
// rise every machine hears.
void attach_trips(engine_api::World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    for (const auto entity : world.holders_of<gameplay_api::PlayingCharacter>()) {
        if (world.has<gameplay_api::PlayerId>(entity) && !world.has<PortalTrips>(entity) &&
            !world.has<engine_api::RetiredEntity>(entity)) {
            world.add<PortalTrips>(entity);
        }
    }
}

// Plays when a body's trip count passes the highest this machine saw. The first sight is silent.
void play_trip_sounds(engine_api::World& world) {
    const auto config = world.resource<const EntryPortalsConfig>();
    const auto client = world.resource<const engine_api::NetLocalClient>();
    world.for_each_named_in_name_order<const gameplay_api::PlayerId, const PortalTrips>(
        [&](engine_api::Entity entity, const gameplay_api::PlayerId& player, const PortalTrips& trips) {
            if (world.has<engine_api::RetiredEntity>(entity)) {
                return;
            }
            auto* heard = world.try_get<TripsHeard>(entity);
            if (heard == nullptr) {
                world.add<TripsHeard>(entity, TripsHeard{.trips = trips.trips});
                return;
            }
            if (trips.trips <= heard->trips) {
                return;
            }
            heard->trips = trips.trips;
            if (config.portal_sound) {
                const std::string id = std::format("portal/{}/{}", world.name_of(entity).value_or(""), trips.trips);
                world.resource<engine_api::SoundEvents>().play(
                    config.portal_sound->event(id, trips.last_arrival, gameplay_api::event_time(client, player)));
            }
        });
}

}  // namespace retreat::modules_entry_portals
