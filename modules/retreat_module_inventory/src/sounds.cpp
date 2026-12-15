// A used item is heard where its user is, on every machine (port of sounds.rs).
#include <cstdint>
#include <format>
#include <map>

#include "internal.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/sound.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_inventory/config.hpp"
#include "retreat_module_inventory/state.hpp"

namespace retreat::modules_inventory {

// Plays when a player's count of uses passes the highest this machine saw. The first sight is silent (a player may
// join in the middle), and a replayed use is not heard again.
void play_use_sounds(engine_api::World& world) {
    const engine_api::NetLocalClient client = world.resource<engine_api::NetLocalClient>();
    const auto& config = world.resource<InventoryConfig>();
    auto& heard = world.resource<HeardUses>().by_entity;
    world.for_each_named_in_name_order<const gameplay_api::PlayerId, const ItemUses, const engine_api::Transform>(
        [&](engine_api::Entity entity, const gameplay_api::PlayerId& player, const ItemUses& uses,
            const engine_api::Transform& transform) {
            if (world.has<engine_api::RetiredEntity>(entity)) {
                return;
            }
            const auto [before, first] = heard.try_emplace(entity.bits, uses.count);
            if (first) {
                return;
            }
            const bool more = uses.count > before->second;
            before->second = more ? uses.count : before->second;
            if (more && config.use_sound) {
                world.resource<engine_api::SoundEvents>().play(
                    config.use_sound->event(std::format("item/{}/{}", player.value, uses.count), transform.translation,
                                            gameplay_api::event_time(client, player)));
            }
        });
}

}  // namespace retreat::modules_inventory
