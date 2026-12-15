// An extraction, heard where the character arrives in the city (crawler phase 6): the traveller's camera goes there
// with it. Extractions are decided where the game is decided, so machines hear them from the synced Extractions of the
// body (ids `extraction/<body>/<count>`); the place is kept in the state because the body is only teleported in the
// physics step.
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

namespace retreat::modules_extraction_portals {

namespace api = engine_api;

void count_extraction(api::World& world, api::Entity body, gameplay_api::Vec3 feet) {
    const auto* counted = world.try_get<const Extractions>(body);
    const std::uint32_t count = counted != nullptr ? counted->count : 0;
    world.add<Extractions>(body, Extractions{.count = count + 1, .last_arrival = feet});
}

// Where the game is decided (the contract's is_authority): every playing body starts at 0, so its first extraction is a
// rise every machine hears.
void attach_extractions(api::World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    for (const auto entity : world.holders_of<gameplay_api::PlayingCharacter>()) {
        if (world.has<gameplay_api::PlayerId>(entity) && !world.has<Extractions>(entity) &&
            !world.has<api::RetiredEntity>(entity)) {
            world.add<Extractions>(entity);
        }
    }
}

// Plays when a body's extraction count passes the highest this machine saw. The first sight is silent.
void play_extraction_sounds(api::World& world) {
    const auto config = world.resource<const ExtractionPortalsConfig>();
    const auto client = world.resource<const api::NetLocalClient>();
    world.for_each_named_in_name_order<const gameplay_api::PlayerId, const Extractions>(
        [&](api::Entity entity, const gameplay_api::PlayerId& player, const Extractions& extractions) {
            if (world.has<api::RetiredEntity>(entity)) {
                return;
            }
            auto* heard = world.try_get<ExtractionsHeard>(entity);
            if (heard == nullptr) {
                world.add<ExtractionsHeard>(entity, ExtractionsHeard{.count = extractions.count});
                return;
            }
            if (extractions.count <= heard->count) {
                return;
            }
            heard->count = extractions.count;
            if (config.extraction_sound) {
                const std::string id =
                    std::format("extraction/{}/{}", world.name_of(entity).value_or(""), extractions.count);
                world.resource<api::SoundEvents>().play(config.extraction_sound->event(
                    id, extractions.last_arrival, gameplay_api::event_time(client, player)));
            }
        });
}

}  // namespace retreat::modules_extraction_portals
