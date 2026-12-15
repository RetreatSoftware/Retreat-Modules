// Which monsters this machine draws at a spot (Rust `shown_at` in `commands.rs`), for the look commands.
#pragma once

#include <string>
#include <vector>

#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_module_monsters/monster.hpp"

namespace retreat::modules_monsters {

// The monsters this machine draws at `spot` (`all`: every one), living or dying, not retired, in name order.
[[nodiscard]] inline std::vector<engine_api::Entity> shown_monsters(engine_api::World& world, const std::string& spot) {
    std::vector<engine_api::Entity> shown;
    world.for_each_named_in_name_order<const Monster>([&](engine_api::Entity entity, const Monster& monster) {
        if (world.has<engine_api::RetiredEntity>(entity) || world.has<engine_api::RemovePhysicsBody>(entity)) {
            return;
        }
        if (spot == "all" || monster.spot == spot) {
            shown.push_back(entity);
        }
    });
    return shown;
}

}  // namespace retreat::modules_monsters
