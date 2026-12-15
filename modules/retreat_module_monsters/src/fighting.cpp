// Marks the monsters that are fighting with the contract's `Fighting` (every machine, from the shared Monster state).
#include "retreat_module_monsters/fighting.hpp"

#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_gameplay_api/fighting.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_module_monsters/config.hpp"
#include "retreat_module_monsters/monster.hpp"
#include "systems.hpp"

namespace retreat::modules_monsters {

void mark_fighting_monsters(engine_api::World& world) {
    if (world.resource<const engine_api::NetReplaying>().replaying) {
        return;
    }
    const MonstersConfig& config = world.resource<const MonstersConfig>();
    world.for_each_named_in_name_order<const Monster>([&](engine_api::Entity entity, const Monster& monster) {
        const gameplay_api::Health* health = world.try_get<const gameplay_api::Health>(entity);
        const bool alive = health == nullptr || health->is_alive();
        const bool retired = world.has<engine_api::RetiredEntity>(entity);
        std::optional<gameplay_api::Fighting> wanted;
        if (alive && !retired && is_fighting(monster.mode)) {
            if (const MonsterKind* kind = config.kind(monster.kind)) {
                wanted = gameplay_api::Fighting{.boss_music = kind->boss_music};
            }
        }
        const gameplay_api::Fighting* marked = world.try_get<const gameplay_api::Fighting>(entity);
        if (wanted.has_value()) {
            if (marked == nullptr || marked->boss_music != wanted->boss_music) {
                world.add<gameplay_api::Fighting>(entity, *wanted);
            }
        } else if (marked != nullptr) {
            world.remove<gameplay_api::Fighting>(entity);
        }
    });
}

}  // namespace retreat::modules_monsters
