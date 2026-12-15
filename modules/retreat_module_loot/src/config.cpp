#include "retreat_module_loot/config.hpp"

#include <algorithm>
#include <cmath>
#include <format>

#include "retreat_engine_api/number_text.hpp"

namespace retreat::modules_loot {

namespace {

bool every_side_positive(gameplay_api::Vec3 size) {
    return std::isfinite(size.x) && std::isfinite(size.y) && std::isfinite(size.z) && size.x > 0.0F && size.y > 0.0F &&
           size.z > 0.0F;
}

}  // namespace

const PickupKind* LootConfig::kind(std::string_view name) const {
    const auto found = std::ranges::find(kinds, name, &PickupKind::kind);
    return found != kinds.end() ? &*found : nullptr;
}

std::expected<void, gameplay_api::GameplayError> LootConfig::validate(const gameplay_api::ItemCatalog& catalog) const {
    const auto fail = [](std::string message) {
        return std::unexpected(gameplay_api::invalid_data(std::move(message)));
    };
    if (!(std::isfinite(reach) && reach > 0.0F)) {
        return fail(std::format("reach must be more than 0, got {}", engine_api::display_number(reach)));
    }
    if (!(std::isfinite(drop_seconds) && drop_seconds >= 0.0F)) {
        return fail("drop_seconds must be 0 or more");
    }
    if (const auto checked = motion.validate(); !checked) {
        return fail(checked.error());
    }
    std::vector<const std::optional<gameplay_api::SoundCue>*> cues;
    cues.reserve(kinds.size() + 1);
    for (const PickupKind& listed : kinds) {
        cues.push_back(&listed.sound);
    }
    cues.push_back(&drop_sound);
    if (const auto checked = gameplay_api::validate_cues(cues); !checked) {
        return std::unexpected(checked.error());
    }
    std::vector<std::pair<std::string, PickupLook>> looks = {{"drop", drop_look}};
    for (const PickupKind& listed : kinds) {
        const std::string& name = listed.kind;
        if (kind(name) != &listed) {
            return fail(std::format("kind `{}` is listed twice", name));
        }
        if (!(std::isfinite(listed.respawn_seconds) && listed.respawn_seconds > 0.0F)) {
            return fail(std::format("kind `{}`: respawn_seconds must be more than 0", name));
        }
        if (listed.contents.empty()) {
            return fail(std::format("kind `{}` holds nothing", name));
        }
        for (const auto& [item, count] : listed.contents) {
            if (catalog.get(item) == nullptr) {
                return fail(std::format("kind `{}`: the catalog has no item `{}`", name, item.value));
            }
            if (count == 0) {
                return fail(std::format("kind `{}`: the count of `{}` is 0", name, item.value));
            }
        }
        looks.emplace_back(name, listed.look);
    }
    for (const auto& [name, look] : looks) {
        if (!every_side_positive(look.size)) {
            return fail(std::format("kind `{}`: every side must be more than 0", name));
        }
    }
    return {};
}

}  // namespace retreat::modules_loot
