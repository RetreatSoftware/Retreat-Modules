// How piles look (chests, drops, corpses) and when the "Loot" panel shows. Render only.
#include <string>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::modules_world_loot {

namespace {

namespace api = engine_api;

[[nodiscard]] api::BoxVisual pile_box(gameplay_api::LootLook look, bool full) {
    switch (look) {
        case gameplay_api::LootLook::Chest:
            return {.size = {1.2F, 0.8F, 0.8F},
                    .color = full ? Vec3{0.75F, 0.5F, 0.2F} : Vec3{0.3F, 0.22F, 0.15F},
                    .glow = full ? 0.4F : 0.0F};
        case gameplay_api::LootLook::Drop:
            return {.size = {0.4F, 0.4F, 0.4F}, .color = {1.0F, 0.8F, 0.2F}, .glow = 1.2F};
        case gameplay_api::LootLook::Corpse:
            // A body lying on the floor, a little lighter while something is left on it.
            return {.size = {1.3F, 0.35F, 0.6F},
                    .color = full ? Vec3{0.55F, 0.18F, 0.16F} : Vec3{0.28F, 0.12F, 0.11F},
                    .glow = full ? 0.25F : 0.0F};
    }
    return {};
}

}  // namespace

// A chest: a box, lighter while it holds something. A drop: a small glowing box that turns.
void dress_piles(api::World& world) {
    struct Change {
        api::Entity pile{};
        PileDressed look;
        bool first = false;
    };
    std::vector<Change> changes;
    world.for_each_unordered<const gameplay_api::LootPile>([&](api::Entity entity, const gameplay_api::LootPile& pile) {
        const PileDressed wanted{.look = pile.look, .full = pile.items > 0};
        const auto* had = world.try_get<const PileDressed>(entity);
        if (had == nullptr || had->look != wanted.look || had->full != wanted.full) {
            changes.push_back({.pile = entity, .look = wanted, .first = had == nullptr});
        }
    });
    for (const auto& change : changes) {
        world.add<PileDressed>(change.pile, change.look);
        world.add<api::BoxVisual>(change.pile, pile_box(change.look.look, change.look.full));
        if (change.first && change.look.look == gameplay_api::LootLook::Drop) {
            world.add<api::VisualMotion>(change.pile,
                                         api::VisualMotion{.turn = 1.5F, .bob_height = 0.1F, .bob_seconds = 1.5F});
        }
    }
}

// The panel shows while this machine's character stands at a pile or has one open.
void show_panel(api::World& world) {
    const auto player = gameplay_api::local_player_id(world.resource<api::NetLocalClient>(),
                                                      world.resource<gameplay_api::SoloPlayer>());
    bool wanted = false;
    if (player) {
        if (const auto playing = gameplay_api::playing_body(world, *player)) {
            const auto open = gameplay_api::container_id(gameplay_api::ContainerKind::Loot, playing->character.id);
            wanted = gameplay_api::container_entity(world, open).has_value() ||
                     pile_in_reach(world, playing->entity).has_value();
        }
    }
    auto& panels = world.resource<api::UiPanels>();
    if (panels.is_visible(loot_panel) != wanted) {
        if (const auto shown = panels.set_visible(loot_panel, wanted); !shown) {
            throw api::FatalError("world_loot: the Loot panel: " + shown.error());
        }
    }
}

}  // namespace retreat::modules_world_loot
