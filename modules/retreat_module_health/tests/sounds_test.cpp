// Death and respawn are heard. Replaces tests/health/sounds.rs:
// each_death_and_each_respawn_has_its_own_sound_id.
#include <algorithm>

#include "harness.hpp"
#include "retreat_engine_api/sound.hpp"

namespace retreat::modules_health::testing {
namespace {

// The ids asked for since the last call, each once.
[[nodiscard]] std::vector<std::string> heard(HealthApp& app) {
    std::vector<std::string> ids;
    auto& requests = app.app.world().resource<engine_api::SoundEvents>().requests;
    for (const auto& event : requests) {
        if (ids.empty() || ids.back() != event.id) {
            ids.push_back(event.id);
        }
    }
    requests.clear();
    return ids;
}

TEST(HealthSounds, EachDeathAndEachRespawnHasItsOwnSoundId) {
    HealthApp app(HealthConfig{
        .death_sound = gameplay_api::SoundCue{.path = "sounds/death.wav", .volume = 0.5F},
        .respawn_sound = gameplay_api::SoundCue{.path = "sounds/respawn.wav", .volume = 0.5F},
    });
    app.ok("health.add_dummy 1");
    app.ticks(protection_ticks + 1);
    EXPECT_TRUE(heard(app).empty()) << "the first life starts silently";
    for (int life = 0; life < 2; ++life) {
        app.ok("health.kill 1");
        app.ticks(3);
        EXPECT_EQ(heard(app), std::vector<std::string>{std::format("death/1/{}", life)});
        app.ticks(respawn_ticks);
        const std::vector<std::string> ids = heard(app);
        EXPECT_NE(std::ranges::find(ids, std::format("respawn/1/{}", life + 1)), ids.end());
        app.ticks(protection_ticks + 1);
        static_cast<void>(heard(app));
    }
}

}  // namespace
}  // namespace retreat::modules_health::testing
