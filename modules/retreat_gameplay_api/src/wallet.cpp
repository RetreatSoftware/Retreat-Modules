#include "retreat_gameplay_api/wallet.hpp"

#include <algorithm>
#include <cmath>

namespace retreat::gameplay_api {

bool ServiceSpots::near(std::string_view kind, Vec3 feet) const {
    return std::ranges::any_of(spots, [kind, feet](const ServiceSpot& spot) {
        const float x = spot.position.x - feet.x;
        const float z = spot.position.z - feet.z;
        return spot.kind == kind && std::sqrt((x * x) + (z * z)) <= spot.radius;
    });
}

}  // namespace retreat::gameplay_api
