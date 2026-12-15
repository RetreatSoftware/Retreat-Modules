// A pickup is heard where its taker is, on every machine, from the synced LastPickup (port of sounds.rs).
#include <cstdint>
#include <format>
#include <map>

#include "internal.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_loot/config.hpp"

namespace retreat::modules_loot {

// Plays when a player's count of pickups passes the highest this machine saw. The first sight is silent (a player may
// join in the middle), and a rewound count is not heard again.
void play_pickup_sounds(engine_api::World& world) {
    const engine_api::NetLocalClient client = world.resource<engine_api::NetLocalClient>();
    const auto& config = world.resource<LootConfig>();
    auto& heard = world.resource<HeardPickups>().by_entity;
    world.for_each_named_in_name_order<const gameplay_api::PlayerId, const gameplay_api::LastPickup,
                                       const engine_api::Transform>(
        [&](engine_api::Entity entity, const gameplay_api::PlayerId& player, const gameplay_api::LastPickup& last,
            const engine_api::Transform& transform) {
            if (world.has<engine_api::RetiredEntity>(entity)) {
                return;
            }
            const auto [before, first] = heard.try_emplace(entity.bits, last.count);
            if (first) {
                return;
            }
            const bool more = last.count > before->second;
            before->second = more ? last.count : before->second;
            if (!more) {
                return;
            }
            const PickupKind* kind = last.kind ? config.kind(*last.kind) : nullptr;
            const auto* cue = last.kind ? (kind != nullptr ? &kind->sound : nullptr) : &config.drop_sound;
            if (cue != nullptr && cue->has_value()) {
                world.resource<engine_api::SoundEvents>().play(
                    (*cue)->event(std::format("loot/{}/{}", player.value, last.count), transform.translation,
                                  gameplay_api::event_time(client, player)));
            }
        });
}

}  // namespace retreat::modules_loot
