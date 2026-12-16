// A purchase, heard by its buyer only, the same everywhere (a UI sound; crawler phase 6; port of `sounds.rs`). Buying
// is decided where the game is decided, so the buyer hears it from the synced, private MarketPurchases on its market
// window (`market/<character>`, given at 0 when the window opens, so the first sight is silent). Taking one's own
// listing back is not a purchase. The id is the bought item's uid (`purchase/<uid>`), so a replay or a reopened window
// never repeats it.
#include <format>
#include <optional>
#include <string>

#include "internal.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/local_player.hpp"

namespace retreat::modules_market {

namespace api = engine_api;

void count_purchase(api::World& world, const gameplay_api::ContainerId& window, gameplay_api::ItemUid item) {
    const auto entity = gameplay_api::container_entity(world, window);
    if (!entity) {
        return;
    }
    const auto* purchases = world.try_get<const MarketPurchases>(*entity);
    const std::uint32_t count = purchases != nullptr ? purchases->count : 0;
    world.add<MarketPurchases>(*entity, MarketPurchases{.count = count + 1, .last_item = item});
}

// Every tick on every machine: plays when this machine's player's market window counts more purchases than this machine
// heard. The first sight of a window is silent.
void play_purchase_sounds(api::World& world) {
    const auto local = gameplay_api::local_player_id(world.resource<api::NetLocalClient>(),
                                                     world.resource<gameplay_api::SoloPlayer>());
    if (!local) {
        return;
    }
    const auto playing = gameplay_api::playing_body(world, *local);
    if (!playing) {
        return;
    }
    world.for_each_named_in_name_order<const gameplay_api::ItemContainer, const MarketPurchases>(
        [&](api::Entity entity, const gameplay_api::ItemContainer& container, const MarketPurchases& purchases) {
            if (world.has<api::RetiredEntity>(entity) || container.character != playing->character.id) {
                return;
            }
            const auto* heard = world.try_get<const PurchasesHeard>(entity);
            if (heard == nullptr) {
                world.add<PurchasesHeard>(entity, PurchasesHeard{.count = purchases.count});
                return;
            }
            if (purchases.count <= heard->count) {
                return;
            }
            world.get<PurchasesHeard>(entity).count = purchases.count;
            const auto& cue = world.resource<MarketConfig>().purchase_sound;
            if (cue) {
                world.resource<api::SoundEvents>().play(cue->event(
                    std::format("purchase/{}", purchases.last_item.value), std::nullopt, api::EffectTime::Present));
            }
        });
}

}  // namespace retreat::modules_market
