// The system that feeds every monster's animator (port of `animate_monsters` in `animate.rs`). Render only.
#include <cmath>
#include <vector>

#include "looks_systems.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_module_monsters/animate.hpp"
#include "retreat_module_monsters/config.hpp"
#include "retreat_module_monsters/monster.hpp"

namespace retreat::modules_monsters {

float frame_seconds(engine_api::World& world) {
    const engine_api::DurationNs nanoseconds = world.resource<engine_api::VirtualTime>().delta_ns();
    return static_cast<float>(static_cast<double>(nanoseconds) / 1e9);
}

// Frame time is the virtual clock, so under a command script every frame is one fixed tick and the pictures are the
// same on every run.
void animate_monsters(engine_api::World& world) {
    const float dt = frame_seconds(world);
    const auto& config = world.resource<const MonstersConfig>();
    world.for_each_named_in_name_order<const Monster>([&](engine_api::Entity entity, const Monster& monster) {
        if (world.has<engine_api::RetiredEntity>(entity)) {
            return;
        }
        const MonsterKind* kind = config.kind(monster.kind);
        if (kind == nullptr) {
            return;
        }
        const MonsterModel* model = config.model_of(*kind);
        if (model == nullptr) {
            return;
        }
        MonsterAnimInput input{.speed = 0.0F,
                               .mode = monster.mode,
                               .health = std::nullopt,
                               .windup_seconds = kind->attack.windup_seconds,
                               .notice_seconds = kind->notice_seconds,
                               .special = monster.special};
        if (const auto* velocity = world.try_get<const engine_api::PhysicsVelocity>(entity)) {
            input.speed =
                std::sqrt((velocity->linear.x * velocity->linear.x) + (velocity->linear.z * velocity->linear.z));
        }
        if (const auto* health = world.try_get<const gameplay_api::Health>(entity)) {
            input.health = health->current();
        }
        if (auto* animator = world.try_get<MonsterAnimator>(entity)) {
            animator->step(model->clips, input, dt);
        } else {
            MonsterAnimator fresh;
            fresh.step(model->clips, input, 0.0F);
            world.add<MonsterAnimator>(entity, std::move(fresh));
        }
    });
}

}  // namespace retreat::modules_monsters
