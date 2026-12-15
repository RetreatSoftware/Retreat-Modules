// Port of `CharacterVisualsConfig::validate`.
#include "retreat_module_character_visuals/config.hpp"

#include <cmath>
#include <cstddef>
#include <format>
#include <utility>

#include "retreat_engine_api/number_text.hpp"

namespace retreat::modules_character_visuals {

namespace {

[[nodiscard]] bool positive(float value) {
    return std::isfinite(value) && value > 0.0F;
}

[[nodiscard]] std::expected<void, std::string> validate_looks(const CharacterVisualsConfig& config) {
    if (!config.item_looks.empty() && !config.layered) {
        return std::unexpected("item_looks need a `layered` model to wear them");
    }
    for (std::size_t index = 0; index < config.item_looks.size(); ++index) {
        const ItemLook& look = config.item_looks[index];
        for (std::size_t other = 0; other < index; ++other) {
            if (config.item_looks[other].base == look.base) {
                return std::unexpected(std::format("item_looks lists base `{}` twice", look.base));
            }
        }
        if (look.model.empty()) {
            return std::unexpected(std::format("item look `{}` has no model", look.base));
        }
    }
    if (!config.eye_view.empty() && !config.layered) {
        return std::unexpected("eye_view hides parts of a `layered` model: set `layered`");
    }
    return {};
}

}  // namespace

std::expected<void, std::string> CharacterVisualsConfig::validate() const {
    for (const auto& [field, value] : {std::pair{"idle_below", idle_below}, std::pair{"run_from", run_from},
                                       std::pair{"air_vertical_speed", air_vertical_speed}}) {
        if (!positive(value)) {
            return std::unexpected(
                std::format("{} must be more than 0, got {}", field, engine_api::display_number(value)));
        }
    }
    if (const auto looks = validate_looks(*this); !looks) {
        return looks;
    }
    if (layered) {
        if (model) {
            return std::unexpected("set `model` or `layered`, not both");
        }
        if (!(positive(layered->scale) && std::isfinite(layered->yaw))) {
            return std::unexpected("layered scale must be more than 0 and yaw finite");
        }
        if (const auto animations = layered->animations.validate(); !animations) {
            return animations;
        }
    }
    if (!model) {
        return {};
    }
    if (!(positive(model->scale) && std::isfinite(model->yaw))) {
        return std::unexpected("model scale must be more than 0 and model yaw finite");
    }
    for (const Clip* clip : {&model->idle, &model->walk, &model->run, &model->air}) {
        if (clip->matched_speed && (std::isnan(*clip->matched_speed) || *clip->matched_speed <= 0.0F)) {
            return std::unexpected(std::format("clip `{}`: matched_speed must be more than 0", clip->name));
        }
        if (!(std::isfinite(clip->rate) && clip->rate >= 0.0F)) {
            return std::unexpected(std::format("clip `{}`: rate must be 0 or more", clip->name));
        }
    }
    return {};
}

}  // namespace retreat::modules_character_visuals
