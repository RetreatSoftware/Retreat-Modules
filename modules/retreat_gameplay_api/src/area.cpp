#include "retreat_gameplay_api/area.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace retreat::gameplay_api {

const Area* MapAreas::at(Vec3 position) const {
    const auto found = std::ranges::find_if(areas, [position](const Area& area) { return area.contains(position); });
    return found == areas.end() ? nullptr : &*found;
}

const Area* MapAreas::home() const {
    const auto found = std::ranges::find_if(areas, &Area::home);
    return found == areas.end() ? nullptr : &*found;
}

const Area* MapAreas::get(std::string_view id) const {
    const auto found = std::ranges::find_if(areas, [id](const Area& area) { return area.id.value == id; });
    return found == areas.end() ? nullptr : &*found;
}

std::vector<SpawnPoint> MapAreas::spawn_points_in(std::span<const SpawnPoint> points, const Area& area) {
    std::vector<SpawnPoint> inside;
    std::ranges::copy_if(points, std::back_inserter(inside),
                         [&area](const SpawnPoint& point) { return area.contains(point.feet); });
    return inside;
}

std::vector<std::string> MapAreas::problems() const {
    std::vector<std::string> problems;
    if (areas.empty()) {
        return problems;
    }
    const auto homes = std::ranges::count_if(areas, &Area::home);
    if (homes != 1) {
        problems.push_back(std::format("{} home areas, exactly 1 is needed", homes));
    }
    for (std::size_t index = 0; index < areas.size(); ++index) {
        const Area& area = areas[index];
        const std::string& id = area.id.value;
        const bool valid_id = !id.empty() && std::ranges::all_of(id, [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
        });
        if (!valid_id) {
            problems.push_back(std::format("area id `{}` must be lowercase letters, digits and `_`", id));
        }
        const std::span<const Area> earlier = std::span(areas).first(index);
        if (std::ranges::any_of(earlier, [&area](const Area& other) { return other.id == area.id; })) {
            problems.push_back(std::format("area id `{}` is used twice", id));
        }
        const bool finite = std::isfinite(area.min.x) && std::isfinite(area.min.y) && std::isfinite(area.max.x) &&
                            std::isfinite(area.max.y);
        if (!(finite && area.min.x < area.max.x && area.min.y < area.max.y)) {
            problems.push_back(std::format("area `{}` needs finite corners with min below max", id));
        }
        if (area.rules.safe && area.rules.pvp) {
            problems.push_back(std::format("area `{}` is safe, so it cannot allow PvP", id));
        }
        for (const Area& other : earlier) {
            const float overlap_x = std::min(area.max.x, other.max.x) - std::max(area.min.x, other.min.x);
            const float overlap_z = std::min(area.max.y, other.max.y) - std::max(area.min.y, other.min.y);
            if (std::min(overlap_x, overlap_z) > 0.0F) {
                problems.push_back(std::format("areas `{}` and `{}` overlap", other.id.value, id));
            }
        }
    }
    return problems;
}

}  // namespace retreat::gameplay_api
