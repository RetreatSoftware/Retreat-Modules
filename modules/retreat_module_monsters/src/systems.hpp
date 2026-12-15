// The module's systems, shared by its source files (the order they run in is `install_monsters`, module.cpp).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "retreat_engine_api/world.hpp"
#include "retreat_module_monsters/config.hpp"
#include "retreat_module_monsters/mode.hpp"
#include "retreat_module_monsters/state.hpp"

namespace retreat::modules_monsters {

// Life and death (life.cpp).
inline constexpr const char* drop_stream = "monsters.drop";
[[nodiscard]] std::string monster_entity_name(const std::string& spot, std::uint32_t life);
[[nodiscard]] std::string drop_stream_key(const std::string& spot, std::uint32_t life);
// Splits `xp` among `dealt` by damage: shares rounded down, what rounding leaves to the top dealer (ties: first name).
[[nodiscard]] std::vector<std::pair<std::string, std::uint32_t>> split_xp(std::uint32_t xp,
                                                                         const std::map<std::string, std::uint32_t>& dealt);
void spawn_due(engine_api::World& world);
void reward_deaths(engine_api::World& world);
void remove_dead(engine_api::World& world);
void age_drops(engine_api::World& world);
void reset_dungeons(engine_api::World& world);

// Thinking and moving (think.cpp).
void think(engine_api::World& world);
void log_bites(engine_api::World& world);

// Specials, shots, fighting mark (special_tick.cpp, shots.cpp, fighting.cpp).
void special_tick(engine_api::World& world, engine_api::Entity entity, const MonsterSpecial& special,
                  const gameplay_api::CharacterSize& body, Mode mode, engine_api::DurationNs timestep_ns);
void release_projectile(engine_api::World& world, const std::string& monster, engine_api::Entity entity,
                        const Vec3& center, float yaw, const MonsterKind& kind, std::uint32_t shots);
void fly_monster_projectiles(engine_api::World& world);
void mark_fighting_monsters(engine_api::World& world);

}  // namespace retreat::modules_monsters

namespace retreat::engine_api {
class App;
}

namespace retreat::modules_monsters {

// Sounds (sounds.cpp).
void count_chitters(engine_api::World& world);
void play_monster_sounds(engine_api::World& world);
// The render-only systems of the Update schedule (install_looks.cpp).
void install_monster_looks(engine_api::App& app);

}  // namespace retreat::modules_monsters
