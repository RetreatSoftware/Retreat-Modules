#include "retreat_module_blood/module.hpp"

#include <format>
#include <map>
#include <string>
#include <vector>

#include "retreat_coresdk_math/trig.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/schedule.hpp"

namespace retreat::modules_blood {

namespace {

constexpr std::uint32_t drops_per_spray = 24;
constexpr std::uint32_t drop_life_ticks = 28;
constexpr float gravity = 9.0F;
constexpr coresdk_math::Vec3 blood_color{0.6F, 0.0F, 0.0F};
// A little light of its own, so it reads in the dark mines.
constexpr float blood_glow = 0.5F;

[[nodiscard]] bool replaying(engine_api::World& world) {
    return world.resource<const engine_api::NetReplaying>().replaying;
}

void spray_on_lost_health(engine_api::World& world) {
    if (replaying(world)) {
        return;
    }
    struct Hurt {
        std::string name;
        gameplay_api::Vec3 at;
    };
    std::vector<Hurt> hurt;
    std::map<std::string, gameplay_api::Health, std::less<>> now;
    const auto& seen = world.resource<BloodMemory>().seen;
    world.for_each_named_in_name_order<const gameplay_api::Health, const engine_api::Transform>(
        [&](engine_api::Entity entity, const gameplay_api::Health& health, const engine_api::Transform& transform) {
            if (world.has<engine_api::RetiredEntity>(entity)) {
                return;
            }
            const std::string name(*world.name_of(entity));
            now.emplace(name, health);
            const auto before = seen.find(name);
            if (before != seen.end() && before->second.max() == health.max() &&
                health.current() < before->second.current()) {
                hurt.push_back({.name = name, .at = transform.translation});
            }
        });
    for (const Hurt& body : hurt) {
        const std::uint64_t spray = ++world.resource<BloodLog>().sprays;
        for (std::uint32_t index = 0; index < drops_per_spray; ++index) {
            const DropLaunch launch = drop_launch(index);
            // The engine draws only named entities; the spray count keeps names unique.
            const auto drop = world.spawn_named(std::format("blood/{}/{}", spray, index));
            if (!drop) {
                continue;
            }
            world.add<engine_api::Transform>(*drop,
                                             engine_api::Transform{.translation = body.at + launch.offset});
            world.add<engine_api::SphereVisual>(
                *drop, engine_api::SphereVisual{.radius = 0.016F + static_cast<float>(index % 3) * 0.009F,
                                                .color = blood_color,
                                                .glow = blood_glow});
            world.add<BloodDrop>(*drop, BloodDrop{.velocity = launch.velocity, .ticks_left = drop_life_ticks});
        }
    }
    world.resource<BloodMemory>().seen = std::move(now);
}

void move_drops(engine_api::World& world) {
    if (replaying(world)) {
        return;
    }
    const float seconds = world.resource<const engine_api::FixedTime>().timestep_seconds();
    world.for_each_named_in_name_order<BloodDrop, engine_api::Transform>(
        [&](engine_api::Entity entity, BloodDrop& drop, engine_api::Transform& transform) {
            --drop.ticks_left;
            if (drop.ticks_left == 0) {
                world.despawn(entity);
                return;
            }
            drop.velocity.y -= gravity * seconds;
            transform.translation += drop.velocity * seconds;
        });
}

engine_api::CommandResult assert_sprays_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::uint64_t>(0, "count");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const std::uint64_t sprays = world.resource<const BloodLog>().sprays;
    if (sprays != *expected) {
        return std::unexpected(args.failure(std::format("{} blood sprays were shown, expected {}", sprays, *expected)));
    }
    return engine_api::CommandOutcome::proceed();
}

}  // namespace

DropLaunch drop_launch(std::uint32_t index) {
    // The golden angle spreads any number of drops evenly around.
    const float angle = static_cast<float>(index) * 2.399'963F;
    const gameplay_api::Vec3 out{coresdk_math::cosine(angle), 0.0F, coresdk_math::sine(angle)};
    const float speed = 0.4F + static_cast<float>(index % 3) * 0.35F;
    const float up = 0.4F + static_cast<float>(index % 4) * 0.4F;
    const gameplay_api::Vec3 y_axis{0.0F, 1.0F, 0.0F};
    return {.offset = (out * 0.32F) + (y_axis * (0.05F + static_cast<float>(index % 5) * 0.06F)),
            .velocity = (out * speed) + (y_axis * up)};
}

void install_blood(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    engine_api::World& world = app.world();
    world.init_resource<BloodLog>();
    world.init_resource<BloodMemory>();
    world.init_resource<engine_api::NetReplaying>();
    engine_api::register_command(app, "assert.blood_sprays", "assert.blood_sprays <count>", &assert_sprays_command);
    // After the tick's damage, before what was lost appears in the world.
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("blood.move_drops", &move_drops,
                                           {std::string(gameplay_api::gameplay_damage_set)},
                                           {std::string(gameplay_api::gameplay_drops_set)}));
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("blood.spray_on_lost_health", &spray_on_lost_health,
                                           {"blood.move_drops"}, {std::string(gameplay_api::gameplay_drops_set)}));
}

}  // namespace retreat::modules_blood
