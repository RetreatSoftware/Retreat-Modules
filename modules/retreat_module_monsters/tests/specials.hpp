// The kinds and helpers the special tests share (port of the helpers of tests/monsters/special.rs).
#pragma once

#include "harness.hpp"

namespace retreat::modules_monsters::testing {

[[nodiscard]] inline MonsterMarkTelegraph mark_telegraph() {
    MonsterMarkTelegraph telegraph;
    telegraph.color = {0.45F, 0.32F, 0.2F};
    telegraph.opacity = 0.3F;
    telegraph.rim = 0.12F;
    telegraph.cracks = 5;
    telegraph.crack_color = {1.0F, 0.45F, 0.12F};
    telegraph.crack_glow = 1.5F;
    telegraph.crack_width = 0.06F;
    return telegraph;
}

// A burrower: swipes within 1.5 m; from 3 to 10 m it burrows (2 s to the hit, hidden and moved at 1.3 s, solid again at
// 1.8 s), hits 1.8 m round the mark for 14, recovers 1.2 s, waits 8 to 14 s.
[[nodiscard]] inline MonsterKind burrower() {
    MonsterKind kind = rat_kind();
    kind.notice_radius = 12.0F;
    MonsterSpecial special;
    special.damage = 14;
    special.min_range = 3.0F;
    special.max_range = 10.0F;
    special.hit_seconds = 2.0F;
    special.recover_seconds = 1.2F;
    special.cooldown_seconds = {8.0F, 14.0F};
    special.radius = 1.8F;
    special.telegraph = mark_telegraph();
    special.relocate = MonsterRelocate{.move_at = 1.3F, .intangible_from = 1.3F, .intangible_until = 1.8F};
    kind.specials = {special};
    return kind;
}

[[nodiscard]] inline MonstersApp burrower_app(MonsterKind kind) {
    return MonstersApp({std::move(kind)}, true);
}

[[nodiscard]] inline const std::vector<std::pair<api::Entity, std::uint32_t>>& hits_of(MonstersApp& app) {
    return app.world().resource<Seen>().hits;
}

// A player with a name of its own at `at` (its middle).
inline api::Entity named_player(MonstersApp& app, const std::string& name, Vec3 at) {
    const auto spawned = app.world().spawn_named(name);
    EXPECT_TRUE(spawned.has_value());
    const api::Entity body = spawned.value_or(api::Entity{});
    app.world().add<gameplay_api::PlayerId>(body, gameplay_api::PlayerId{.value = 0});
    app.world().add<api::Transform>(body, api::Transform{.translation = at});
    app.world().add<gameplay_api::Health>(body, gameplay_api::Health::full(100));
    app.world().add<gameplay_api::CombatFaction>(body, gameplay_api::CombatFaction::player());
    return body;
}

inline void place(MonstersApp& app, api::Entity body, Vec3 at) {
    app.world().add<api::Transform>(body, api::Transform{.translation = at});
}

[[nodiscard]] inline std::string problems_of(MonsterKind kind) {
    MonstersConfig config;
    config.kinds = {std::move(kind)};
    std::string text;
    for (const std::string& problem : config.problems()) {
        text += problem + "\n";
    }
    return text;
}

[[nodiscard]] inline float distance_between(const Vec3& a, const Vec3& b) {
    const Vec3 d = a - b;
    return std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
}

}  // namespace retreat::modules_monsters::testing
