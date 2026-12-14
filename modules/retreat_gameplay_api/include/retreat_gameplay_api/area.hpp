// Areas (port of `area.rs`): the city and the dungeons are areas of one map, placed far apart in one physics world. An
// area is map data with rules; a character is in exactly one area (InArea). This is the seam where areas later move to
// servers of their own.
#pragma once

#include <compare>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/spawn.hpp"

namespace retreat::gameplay_api {

// An area of the map (`city`, `dungeon_1`).
struct AreaId {
    std::string value;
    static void net_fields(auto& self, auto&& field) {
        field("value", self.value);
    }
    [[nodiscard]] auto operator<=>(const AreaId&) const = default;
};

// What is allowed in an area. Data of the map, never code.
struct AreaRules {
    // Nobody can be hurt here (the city).
    bool safe = false;
    // Players may hurt players here. Never true in a safe area.
    bool pvp = false;
    // The difficulty tier (0 for the city).
    std::uint32_t tier = 0;
    // Characters above this level may not enter; empty: no limit.
    std::optional<std::uint32_t> max_entry_level;
    [[nodiscard]] bool operator==(const AreaRules&) const = default;
};

// One area: a horizontal rectangle of the map (any height) with its rules.
struct Area {
    AreaId id;
    // The name players see (`City`).
    std::string name;
    AreaRules rules;
    // Smallest x and z inside.
    Vec2 min;
    // Largest x and z inside.
    Vec2 max;
    // New characters start here (exactly one area of a map is the home).
    bool home = false;

    // True when `position` (any height) is inside the rectangle.
    [[nodiscard]] bool contains(Vec3 position) const {
        return position.x >= min.x && position.x <= max.x && position.z >= min.y && position.z <= max.y;
    }
    [[nodiscard]] bool operator==(const Area&) const = default;
};

// The loaded map's areas (empty for a map without areas, such as the arena). A resource filled by the map module.
struct MapAreas {
    std::vector<Area> areas;

    // The area containing `position`; nullptr when none.
    [[nodiscard]] const Area* at(Vec3 position) const;
    // The area new characters start in; nullptr when none.
    [[nodiscard]] const Area* home() const;
    // The area called `id`; nullptr when none.
    [[nodiscard]] const Area* get(std::string_view id) const;
    // The spawn points that lie in `area`, in their order.
    [[nodiscard]] static std::vector<SpawnPoint> spawn_points_in(std::span<const SpawnPoint> points, const Area& area);
    // Every problem of the areas, each saying what to fix (empty: fine). Ids are one word of lowercase letters, digits
    // and `_`, used once; rectangles are not empty and do not overlap; exactly one area is the home; a safe area
    // allows no PvP.
    [[nodiscard]] std::vector<std::string> problems() const;
};

// The area a character is in (on the character; shared state). Kept by the `areas` module.
struct InArea {
    AreaId area;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.in_area"};
    static void net_fields(auto& self, auto&& field) {
        field("area", self.area);
    }
    [[nodiscard]] bool operator==(const InArea&) const = default;
};

}  // namespace retreat::gameplay_api
