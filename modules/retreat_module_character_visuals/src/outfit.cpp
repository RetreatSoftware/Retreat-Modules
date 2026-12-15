// Port of the pure half of `outfit.rs`.
#include "retreat_module_character_visuals/outfit.hpp"

#include <algorithm>

namespace retreat::modules_character_visuals {

namespace {

void add_once(std::vector<std::string>& parts, const std::string& part) {
    if (std::ranges::find(parts, part) == parts.end()) {
        parts.push_back(part);
    }
}

}  // namespace

engine_api::CharacterOutfit outfit_for(const gameplay_api::ShownEquipment& worn, const std::vector<ItemLook>& looks) {
    engine_api::CharacterOutfit outfit;
    for (const gameplay_api::WornItem& item : worn.worn) {
        const auto look = std::ranges::find(looks, item.base, &ItemLook::base);
        if (look == looks.end()) {
            continue;
        }
        outfit.attachments.push_back({.model = look->model, .mount = look->mount});
        for (const std::string& part : look->hides) {
            add_once(outfit.hidden_parts, part);
        }
    }
    return outfit;
}

engine_api::CharacterOutfit eye_view_outfit(engine_api::CharacterOutfit outfit, const EyeViewHides& hides) {
    std::erase_if(outfit.attachments, [&](const engine_api::VisualAttachment& attachment) {
        return attachment.mount.kind == engine_api::AttachmentMount::Kind::Joint &&
               std::ranges::find(hides.joints, attachment.mount.joint) != hides.joints.end();
    });
    for (const std::string& part : hides.parts) {
        add_once(outfit.hidden_parts, part);
    }
    return outfit;
}

}  // namespace retreat::modules_character_visuals
