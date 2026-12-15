#include "retreat_module_fox_walk/module.hpp"

#include <cmath>
#include <cstddef>
#include <expected>
#include <string>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/number_text.hpp"

namespace retreat::modules_fox_walk {

namespace {

constexpr const char* idle_clip = "Survey";
constexpr const char* walk_clip = "Walk";
constexpr const char* run_clip = "Run";

[[nodiscard]] engine_api::ClipPlayback weighted(const char* clip, float weight) {
    engine_api::ClipPlayback playback = engine_api::ClipPlayback::loop(clip);
    playback.weight = weight;
    return playback;
}

engine_api::CommandResult set_speed_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto expected = args.expect_count(2); !expected) {
        return std::unexpected(expected.error());
    }
    const auto model_name = args.parse<std::string>(0, "model");
    if (!model_name) {
        return std::unexpected(model_name.error());
    }
    const auto speed = args.parse<float>(1, "speed");
    if (!speed) {
        return std::unexpected(speed.error());
    }
    if (!(std::isfinite(*speed) && *speed >= 0.0F && *speed <= max_speed)) {
        return std::unexpected(args.failure("<speed> must be from 0 to " + engine_api::display_number(max_speed) +
                                            ", got " + engine_api::display_number(*speed)));
    }
    const auto model = world.find_by_name(*model_name);
    if (!model) {
        std::size_t found = 0;
        world.for_each_named_in_name_order<>(
            [&](engine_api::Entity entity) { found += world.name_of(entity) == *model_name ? 1U : 0U; });
        return std::unexpected(args.failure("expected exactly one entity named `" + *model_name + "`, found " +
                                            std::to_string(found) +
                                            "; spawn the model first (`model.spawn`) and give each entity a unique "
                                            "Name"));
    }
    world.add<engine_api::AnimationPlayback>(*model, engine_api::AnimationPlayback{.clips = clips_for_speed(*speed)});
    return engine_api::CommandOutcome::proceed();
}

}  // namespace

std::vector<engine_api::ClipPlayback> clips_for_speed(float speed) {
    if (speed <= idle_max_speed) {
        return {weighted(idle_clip, 1.0F)};
    }
    if (speed < walk_speed) {
        const float walk = (speed - idle_max_speed) / (walk_speed - idle_max_speed);
        return {weighted(idle_clip, 1.0F - walk), weighted(walk_clip, walk)};
    }
    if (speed < run_speed) {
        const float run = (speed - walk_speed) / (run_speed - walk_speed);
        return {weighted(walk_clip, 1.0F - run), weighted(run_clip, run)};
    }
    return {weighted(run_clip, 1.0F)};
}

void install_fox_walk(engine_api::App& app) {
    engine_api::register_command(app, "fox.set_speed", "fox.set_speed <model> <speed>", &set_speed_command);
}

}  // namespace retreat::modules_fox_walk
