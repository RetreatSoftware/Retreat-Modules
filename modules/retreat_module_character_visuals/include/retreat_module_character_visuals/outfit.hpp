// What a character wears, drawn on its model: the contract's `ShownEquipment` (the base of every equipped item,
// public) turned into the engine's `CharacterOutfit` through the game's item looks. Render only, derived on every
// machine from shared state.
#pragma once

#include <string>
#include <vector>

#include "retreat_engine_api/character_visual.hpp"
#include "retreat_gameplay_api/shown_equipment.hpp"

namespace retreat::modules_character_visuals {

/// How one item base looks when worn: a model and the body parts it replaces. Game data.
struct ItemLook {
    /// The item base id (`short_sword`).
    std::string base{};
    /// A glTF path in the app's assets.
    std::string model{};
    /// On a socket joint (weapons, shields, helmets) or skinned to the character's skeleton (armor made on the same
    /// skeleton).
    engine_api::AttachmentMount mount{};
    /// Nodes of the character model it replaces (`body_torso`), hidden while it is worn so the two never overlap.
    std::vector<std::string> hides{};

    [[nodiscard]] bool operator==(const ItemLook&) const = default;
};

/// The parts of a `layered` model that would cover a first-person view.
struct EyeViewHides {
    /// Model nodes (glTF names, `body_head`) not drawn.
    std::vector<std::string> parts{};
    /// Socket joints (`socket_head`) whose worn items are not drawn (a helmet).
    std::vector<std::string> joints{};

    [[nodiscard]] bool empty() const {
        return parts.empty() && joints.empty();
    }
    [[nodiscard]] bool operator==(const EyeViewHides&) const = default;
};

/// The outfit for what is worn, in the order the slots are listed; a base without a look is not drawn. Parts hidden by
/// two pieces are listed once.
[[nodiscard]] engine_api::CharacterOutfit outfit_for(const gameplay_api::ShownEquipment& worn,
                                                     const std::vector<ItemLook>& looks);

/// `outfit` as seen from the wearer's own eyes: the eye view's parts hidden too, and nothing worn on its joints (a
/// helmet) drawn.
[[nodiscard]] engine_api::CharacterOutfit eye_view_outfit(engine_api::CharacterOutfit outfit,
                                                          const EyeViewHides& hides);

}  // namespace retreat::modules_character_visuals
