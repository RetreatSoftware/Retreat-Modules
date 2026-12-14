#include "retreat_combat_kit/strike.hpp"

#include "retreat_combat_kit/who.hpp"
#include "retreat_engine_api/lag_compensation.hpp"
#include "retreat_gameplay_api/messages.hpp"

namespace retreat::combat_kit {

std::vector<engine_api::Entity> swing_hits(engine_api::World& world, const Swing& swing, double view_tick) {
    std::vector<engine_api::Entity> exclude = dead_combatants(world);
    exclude.push_back(swing.attacker);
    const engine_api::ArcCast cast{.origin = swing.origin,
                                   .forward = swing.forward,
                                   .up = {0.0F, 1.0F, 0.0F},
                                   .arc_degrees = swing.arc_degrees,
                                   .reach = swing.reach,
                                   .radius = swing.radius,
                                   .rays = swing.rays,
                                   .exclude = exclude};
    std::vector<engine_api::Entity> hit;
    for (const engine_api::CastHit& touched : engine_api::cast_arc_at(world, cast, view_tick)) {
        if (!may_harm(world, swing.attacker, touched.entity)) {
            continue;
        }
        gameplay_api::write_message(world, gameplay_api::HitRequested{.target = touched.entity,
                                                                      .attacker = swing.attacker,
                                                                      .amount = swing.damage,
                                                                      .kind = swing.kind,
                                                                      .from = swing.origin});
        hit.push_back(touched.entity);
    }
    return hit;
}

}  // namespace retreat::combat_kit
