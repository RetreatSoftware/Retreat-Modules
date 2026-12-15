// Slow, capped recovery (port of recovery.rs).
#include "retreat_module_crawler_health/recovery.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_module_crawler_health/config.hpp"
#include "systems.hpp"

namespace retreat::modules_crawler_health {

namespace {

constexpr std::uint32_t saturating_add(std::uint32_t a, std::uint32_t b) {
    return a > std::numeric_limits<std::uint32_t>::max() - b ? std::numeric_limits<std::uint32_t>::max() : a + b;
}

constexpr std::uint32_t saturating_mul(std::uint32_t a, std::uint32_t b) {
    const std::uint64_t product = static_cast<std::uint64_t>(a) * b;
    return product > std::numeric_limits<std::uint32_t>::max() ? std::numeric_limits<std::uint32_t>::max()
                                                               : static_cast<std::uint32_t>(product);
}

}  // namespace

void HealthRecovery::after_damage(std::uint32_t lost, std::uint32_t percent) {
    pool_milli = saturating_add(pool_milli, saturating_mul(saturating_mul(lost, gameplay_api::milli) / 100,
                                                           std::min<std::uint32_t>(percent, 100)));
}

std::uint32_t HealthRecovery::tick(const gameplay_api::Health& health, std::uint32_t rate_milli) {
    if (!health.is_alive() || health.current() >= health.max()) {
        *this = HealthRecovery{};
        return 0;
    }
    const std::uint32_t step = std::min(rate_milli, pool_milli);
    pool_milli -= step;
    carry_milli += step;
    const std::uint32_t points = carry_milli / gameplay_api::milli;
    carry_milli %= gameplay_api::milli;
    return points;
}

// Every player with a pool recovers a little each tick.
void recover(engine_api::World& world) {
    const CrawlerHealthConfig config = world.resource<CrawlerHealthConfig>();
    const float seconds = world.resource<engine_api::FixedTime>().timestep_seconds();
    const auto rate = static_cast<std::uint32_t>(
        std::round(config.recovery_per_second * static_cast<float>(gameplay_api::milli) * seconds));
    world.for_each_named_in_name_order<gameplay_api::Health, HealthRecovery>(
        [&](engine_api::Entity entity, gameplay_api::Health& health, HealthRecovery& recovery) {
            if (world.has<engine_api::RetiredEntity>(entity)) {
                return;
            }
            HealthRecovery next = recovery;
            const std::uint32_t points = next.tick(health, rate);
            if (!(next == recovery)) {
                recovery = next;
            }
            if (points > 0) {
                gameplay_api::Health healed = health;
                healed.heal(points);
                if (!(healed == health)) {
                    health = healed;
                }
            }
        });
}

}  // namespace retreat::modules_crawler_health
