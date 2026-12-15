// The render-only half of the module: the Update systems, chained in the Rust plugin's order (`lib.rs`). Looks follow
// the frame's fixed ticks: `Update`, before the engine draws.
#include <array>
#include <string>
#include <vector>

#include "looks_systems.hpp"
#include "retreat_engine_api/app.hpp"
#include "systems.hpp"

namespace retreat::modules_monsters {

namespace {

struct LooksSystem {
    const char* id;
    engine_api::SystemFn run;
};

// In the order they run: each after the one before it.
constexpr std::array<LooksSystem, 8> looks_systems{{
    {.id = "monsters.animate", .run = &animate_monsters},
    {.id = "monsters.dress", .run = &dress_monsters},
    {.id = "monsters.flash_hits", .run = &flash_hit_monsters},
    {.id = "monsters.glow", .run = &glow_monsters},
    {.id = "monsters.dress_projectiles", .run = &dress_monster_projectiles},
    {.id = "monsters.show_telegraphs", .run = &show_telegraphs},
    {.id = "monsters.throw_fragments", .run = &throw_fragments},
    {.id = "monsters.show_marks", .run = &show_marks},
}};

}  // namespace

void install_monster_looks(engine_api::App& app) {
    const char* before = nullptr;
    for (const LooksSystem& system : looks_systems) {
        std::vector<std::string> after;
        if (before != nullptr) {
            after.emplace_back(before);
        }
        app.add_system(engine_api::Schedule::Update, engine_api::system_desc(system.id, system.run, std::move(after)));
        before = system.id;
    }
}

}  // namespace retreat::modules_monsters
