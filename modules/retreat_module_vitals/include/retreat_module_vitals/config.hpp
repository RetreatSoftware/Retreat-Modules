// The module's placeholder numbers (port of `VitalsConfig`).
#pragma once

#include <cstdint>
#include <expected>

#include "retreat_gameplay_api/types.hpp"

namespace retreat::modules_vitals {

// A game changes these by inserting the resource before installing the module.
struct VitalsConfig {
    // Pools of a character without CharacterStats.
    std::uint32_t base_stamina = 100;
    std::uint32_t base_mana = 50;
    float stamina_per_second = 25.0F;
    float mana_per_second = 2.0F;

    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, gameplay_api::GameplayError> validate() const;
    [[nodiscard]] bool operator==(const VitalsConfig&) const = default;
};

}  // namespace retreat::modules_vitals
