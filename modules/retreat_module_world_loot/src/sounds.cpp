// An item taken from a pile, heard by the player who took it, the same everywhere (a UI sound). Taking is another
// module's move (`bag.put`, `equipment.put`), so this module hears it from the synced, private item state: an item that
// was in this machine's player's loot window (`loot/<character>`) and is now in another container was taken. The id is
// the item's uid (`loot/<uid>`, unique for good), so a replay never repeats it. An item that leaves with the closing
// window (removed, not moved) is not a take.
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::modules_world_loot {

namespace api = engine_api;

// Every tick on every machine: plays the take sound for each item that left this machine's player's loot window for
// another container since the last tick.
void play_take_sounds(api::World& world) {
    const auto local = gameplay_api::local_player_id(world.resource<api::NetLocalClient>(),
                                                     world.resource<gameplay_api::SoloPlayer>());
    const auto playing = local ? gameplay_api::playing_body(world, *local) : std::nullopt;
    if (!playing) {
        world.resource<ItemsInWindow>().items.clear();
        return;
    }
    const auto window = gameplay_api::container_id(gameplay_api::ContainerKind::Loot, playing->character.id);
    const std::set<gameplay_api::ItemUid> before = world.resource<ItemsInWindow>().items;
    std::set<gameplay_api::ItemUid> now;
    std::set<gameplay_api::ItemUid> taken;
    world.for_each_unordered<const gameplay_api::GridItem, const gameplay_api::ItemPlace>(
        [&](api::Entity entity, const gameplay_api::GridItem& item, const gameplay_api::ItemPlace& place) {
            if (world.has<api::RetiredEntity>(entity) || world.has<api::RemoveNetEntity>(entity)) {
                return;
            }
            if (place.container == window) {
                now.insert(item.uid);
            } else if (before.contains(item.uid)) {
                taken.insert(item.uid);
            }
        });
    world.resource<ItemsInWindow>().items = std::move(now);
    const auto cue = world.resource<WorldLootConfig>().take_sound;
    if (!cue) {
        return;
    }
    for (const auto uid : taken) {
        world.resource<api::SoundEvents>().play(
            cue->event("loot/" + std::to_string(uid.value), std::nullopt, api::EffectTime::Present));
    }
}

}  // namespace retreat::modules_world_loot
