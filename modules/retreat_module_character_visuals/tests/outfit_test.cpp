// Replaces tests/character_visuals/outfit.rs: worn_items_become_attachments_and_hide_what_they_replace,
// seen_from_the_eyes_the_head_and_a_helmet_are_not_drawn.
#include "retreat_module_character_visuals/outfit.hpp"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace retreat::modules_character_visuals {
namespace {

using engine_api::AttachmentMount;
using gameplay_api::EquipSlot;
using Names = std::vector<std::string>;

AttachmentMount joint(const std::string& name) {
    return {.kind = AttachmentMount::Kind::Joint, .joint = name};
}

ItemLook look(const std::string& base, AttachmentMount mount, Names hides = {}) {
    return {.base = base, .model = "items/" + base + ".glb", .mount = std::move(mount), .hides = std::move(hides)};
}

Names models(const engine_api::CharacterOutfit& outfit) {
    Names listed;
    for (const auto& attachment : outfit.attachments) {
        listed.push_back(attachment.model);
    }
    return listed;
}

TEST(Outfit, WornItemsBecomeAttachmentsAndHideWhatTheyReplace) {
    const std::vector<ItemLook> looks{look("sword", joint("socket_hand_r")), look("shirt", {}, {"body_torso"}),
                                      look("robe", {}, {"body_torso", "body_legs"})};
    const gameplay_api::ShownEquipment worn{.worn = {{.slot = EquipSlot::Chest, .base = "robe"},
                                                     {.slot = EquipSlot::Legs, .base = "shirt"},
                                                     {.slot = EquipSlot::MainHand, .base = "sword"},
                                                     {.slot = EquipSlot::OffHand, .base = "no_look"}}};
    const auto outfit = outfit_for(worn, looks);
    EXPECT_EQ(models(outfit), (Names{"items/robe.glb", "items/shirt.glb", "items/sword.glb"}));
    EXPECT_EQ(outfit.hidden_parts, (Names{"body_torso", "body_legs"}));
    EXPECT_EQ(outfit_for({}, looks), engine_api::CharacterOutfit{});
}

TEST(Outfit, SeenFromTheEyesTheHeadAndAHelmetAreNotDrawn) {
    const std::vector<ItemLook> looks{look("sword", joint("socket_hand_r")), look("cap", joint("socket_head")),
                                      look("shirt", {}, {"body_torso"})};
    const gameplay_api::ShownEquipment worn{.worn = {{.slot = EquipSlot::Head, .base = "cap"},
                                                     {.slot = EquipSlot::Chest, .base = "shirt"},
                                                     {.slot = EquipSlot::MainHand, .base = "sword"}}};
    const EyeViewHides hides{.parts = {"body_head"}, .joints = {"socket_head"}};
    const auto seen = eye_view_outfit(outfit_for(worn, looks), hides);
    EXPECT_EQ(models(seen), (Names{"items/shirt.glb", "items/sword.glb"}));
    EXPECT_EQ(seen.hidden_parts, (Names{"body_torso", "body_head"}));
    EXPECT_EQ(eye_view_outfit({}, {}), engine_api::CharacterOutfit{});
}

}  // namespace
}  // namespace retreat::modules_character_visuals
