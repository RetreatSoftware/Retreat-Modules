// What lies on the map, and the module's numbers (port of config.rs). A game changes them by inserting the resource
// before installing. The default has no pickups at all.
#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retreat_engine_api/visuals.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/sound.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::modules_loot {

// How a pickup is drawn: a glowing box.
struct PickupLook {
    // sRGB 0-1.
    gameplay_api::Vec3 color;
    // Width, height and depth, metres.
    gameplay_api::Vec3 size;
};

// What one kind of spot holds.
struct PickupKind {
    // The map's name for the kind of spot (`health`).
    std::string kind;
    // What one taking gives, in this order.
    std::vector<std::pair<gameplay_api::ItemId, std::uint32_t>> contents;
    // How long until it is there again.
    float respawn_seconds = 0.0F;
    PickupLook look;
    // Heard when it is taken.
    std::optional<gameplay_api::SoundCue> sound;
};

struct LootConfig {
    std::vector<PickupKind> kinds;
    // How near a player's feet must be, horizontally, metres.
    float reach = 0.9F;
    // How long the dead's items lie there; 0 drops nothing.
    float drop_seconds = 20.0F;
    PickupLook drop_look{.color = {0.9F, 0.9F, 0.9F}, .size = {0.35F, 0.35F, 0.35F}};
    // Heard when something is taken from the dead.
    std::optional<gameplay_api::SoundCue> drop_sound;
    // How every pickup turns and bobs (only what is drawn moves).
    engine_api::VisualMotion motion{.turn = 1.5F, .bob_height = 0.1F, .bob_seconds = 2.0F};

    // nullptr when there is no such kind.
    [[nodiscard]] const PickupKind* kind(std::string_view name) const;
    // What is wrong, naming the field and the kind.
    [[nodiscard]] std::expected<void, gameplay_api::GameplayError> validate(
        const gameplay_api::ItemCatalog& catalog) const;
};

}  // namespace retreat::modules_loot
