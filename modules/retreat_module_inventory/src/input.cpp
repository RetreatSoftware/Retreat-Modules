// This machine's use button, turned into a command line (port of input.rs).
#include <format>
#include <optional>

#include "internal.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/local_player.hpp"

namespace retreat::modules_inventory {

// A press uses the first usable item carried, in catalog order.
void send_input(engine_api::World& world) {
    // A replay runs the recorded inputs; this tick's buttons are not new.
    if (world.resource<engine_api::NetReplaying>().replaying) {
        return;
    }
    const bool down = world.resource<engine_api::InputActions>().is_held("inventory_use");
    auto& button = world.resource<UseButton>();
    const bool pressed = down && !button.was_down;
    button.was_down = down;
    if (!pressed) {
        return;
    }
    const auto local = gameplay_api::local_player_id(world.resource<engine_api::NetLocalClient>(),
                                                     world.resource<gameplay_api::SoloPlayer>());
    const auto character = local ? gameplay_api::character_of(world, *local) : std::nullopt;
    if (!character) {
        return;
    }
    const auto* inventory = world.try_get<const gameplay_api::Inventory>(*character);
    // Nothing to heal is not worth a command (and would be refused with a warning without a network).
    const auto* health = world.try_get<const gameplay_api::Health>(*character);
    if (inventory == nullptr || health == nullptr || !health->is_alive() || health->current() >= health->max()) {
        return;
    }
    for (const auto& item : world.resource<gameplay_api::ItemCatalog>().items) {
        if (item.kind.kind == gameplay_api::ItemKind::Kind::Heal && inventory->count(item.id) > 0) {
            gameplay_api::issue(world, std::format("inventory.use {}", item.id.value));
            return;
        }
    }
}

}  // namespace retreat::modules_inventory
