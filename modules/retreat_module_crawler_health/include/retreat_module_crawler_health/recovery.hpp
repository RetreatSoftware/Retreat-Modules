// Slow, capped recovery (decided with the user 2026-11-28): after damage, a player gets back only
// CrawlerHealthConfig::recovery_percent of the hit points it lost, slowly (recovery_per_second), then it stops; the
// rest needs healing (abilities, later consumables).
#pragma once

#include <cstdint>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/health.hpp"

namespace retreat::modules_crawler_health {

// On a player's body (shared, so every machine recovers the same): thousandths of hit points still to come back, and
// the thousandths collected towards the next whole point.
struct HealthRecovery {
    std::uint32_t pool_milli = 0;
    std::uint32_t carry_milli = 0;

    // Adds the share of `lost` hit points that will come back (pure, saturating).
    void after_damage(std::uint32_t lost, std::uint32_t percent);
    // One tick (pure): moves up to `rate_milli` from the pool towards the next point and returns the whole points to
    // heal. A full or dead character recovers nothing and its pool empties.
    [[nodiscard]] std::uint32_t tick(const gameplay_api::Health& health, std::uint32_t rate_milli);

    static constexpr engine_api::NetStateInfo net{.id = "crawler_health.recovery"};
    static void net_fields(auto& self, auto&& field) {
        field("pool_milli", self.pool_milli);
        field("carry_milli", self.carry_milli);
    }
    [[nodiscard]] bool operator==(const HealthRecovery&) const = default;
};

}  // namespace retreat::modules_crawler_health
