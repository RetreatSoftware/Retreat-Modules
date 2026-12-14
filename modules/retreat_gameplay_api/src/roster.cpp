#include "retreat_gameplay_api/roster.hpp"

namespace retreat::gameplay_api {

std::vector<RosterEntry> PlayerRoster::default_entries() {
    const auto entry = [](const char* name, float red, float green, float blue) {
        return RosterEntry{.name = name, .color = engine_api::SrgbColor{red, green, blue}};
    };
    return {entry("Red", 0.95F, 0.35F, 0.3F),     entry("Blue", 0.35F, 0.6F, 1.0F),
            entry("Green", 0.4F, 0.85F, 0.4F),    entry("Yellow", 1.0F, 0.85F, 0.25F),
            entry("Purple", 0.75F, 0.45F, 0.95F), entry("Orange", 1.0F, 0.6F, 0.15F),
            entry("Cyan", 0.3F, 0.9F, 0.9F),      entry("White", 0.95F, 0.95F, 0.95F)};
}

std::expected<void, GameplayError> PlayerRoster::validate() const {
    if (entries.empty()) {
        return std::unexpected(invalid_data("the roster needs at least one entry"));
    }
    return {};
}

}  // namespace retreat::gameplay_api
