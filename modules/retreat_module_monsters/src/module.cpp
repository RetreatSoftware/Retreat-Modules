#include "retreat_module_monsters/module.hpp"

#include <string>
#include <vector>

#include "commands.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/visual_effects.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_module_monsters/sounds.hpp"
#include "systems.hpp"

namespace retreat::modules_monsters {

namespace {

// Adds a FixedUpdate system to a gameplay set, after `after` when given.
void add_in_set(engine_api::App& app, const char* id, engine_api::SystemFn run, std::string_view set,
                const char* after = nullptr) {
    std::vector<std::string> afters;
    if (after != nullptr) {
        afters.emplace_back(after);
    }
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc(id, run, std::move(afters), {}, {std::string(set)}));
}

void add_systems(engine_api::App& app) {
    const std::string_view act = gameplay_api::gameplay_act_set;
    add_in_set(app, "monsters.spawn_due", &spawn_due, act);
    add_in_set(app, "monsters.think", &think, act, "monsters.spawn_due");
    // After `think`, so a glob thrown this tick starts flying from where it left; its hits are written in `Act`, before
    // health applies them.
    add_in_set(app, "monsters.fly_projectiles", &fly_monster_projectiles, act, "monsters.think");
    add_in_set(app, "monsters.count_chitters", &count_chitters, act, "monsters.fly_projectiles");
    const std::string_view rewards = gameplay_api::gameplay_rewards_set;
    add_in_set(app, "monsters.log_bites", &log_bites, rewards);
    add_in_set(app, "monsters.reward_deaths", &reward_deaths, rewards);
    const std::string_view drops = gameplay_api::gameplay_drops_set;
    add_in_set(app, "monsters.age_drops", &age_drops, drops);
    add_in_set(app, "monsters.remove_dead", &remove_dead, drops, "monsters.age_drops");
    add_in_set(app, "monsters.reset_dungeons", &reset_dungeons, drops, "monsters.remove_dead");
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("monsters.play_sounds", &play_monster_sounds,
                                           {std::string(gameplay_api::gameplay_respawned_set)}));
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("monsters.mark_fighting", &mark_fighting_monsters,
                                           {std::string(gameplay_api::gameplay_respawned_set)}));
}

void add_commands(engine_api::App& app) {
    engine_api::register_command(app, "monsters.kill_all", "monsters.kill_all", &kill_all_command);
    engine_api::register_command(app, "monsters.respawn_now", "monsters.respawn_now", &respawn_now_command);
    engine_api::register_command(app, "assert.monsters", "assert.monsters <alive>", &assert_count_command);
    engine_api::register_command(app, "assert.monsters_seen", "assert.monsters_seen <count>", &assert_seen_command);
    engine_api::register_command(app, "assert.monster_alive", "assert.monster_alive <spot>", &assert_alive_command);
    engine_api::register_command(app, "assert.monster_dead", "assert.monster_dead <spot>", &assert_dead_command);
    engine_api::register_command(
        app, "assert.monster_mode",
        "assert.monster_mode <spot> <idle|notice|chase|back|windup|recover|return|special|special_recover>",
        &assert_mode_command);
    engine_api::register_command(app, "monsters.freeze", "monsters.freeze <spot|all> <on|off>", &freeze_command);
    engine_api::register_command(app, "monsters.pose", "monsters.pose <spot|all> <clip|off> [seconds]", &pose_command);
    engine_api::register_command(app, "assert.monster_clip", "assert.monster_clip <spot> <base|head> <clip|nothing>",
                                 &assert_clip_command);
    engine_api::register_command(app, "assert.monster_body", "assert.monster_body <spot> <shown|gone>",
                                 &assert_body_command);
    engine_api::register_command(app, "assert.monster_bite", "assert.monster_bite <spot> <ticks>",
                                 &assert_bite_command);
    engine_api::register_command(app, "assert.monster_release", "assert.monster_release <spot> <ticks>",
                                 &assert_release_command);
    engine_api::register_command(app, "assert.monster_telegraph", "assert.monster_telegraph <spot> <shown|gone>",
                                 &assert_telegraph_command);
    engine_api::register_command(app, "assert.monster_fragments", "assert.monster_fragments <spot> <count>",
                                 &assert_fragments_command);
    engine_api::register_command(app, "assert.monster_glow", "assert.monster_glow <spot> <material> <min> <max>",
                                 &assert_glow_command);
    engine_api::register_command(app, "assert.monster_mark", "assert.monster_mark <spot> <shown|gone>",
                                 &assert_mark_command);
    engine_api::register_command(app, "assert.monster_marks", "assert.monster_marks <spot> <count>",
                                 &assert_marks_command);
    engine_api::register_command(app, "assert.monster_rocks", "assert.monster_rocks <spot> <count>",
                                 &assert_rocks_command);
    engine_api::register_command(app, "assert.monster_dust", "assert.monster_dust <spot> <count>",
                                 &assert_dust_command);
    engine_api::register_command(app, "assert.monster_intangible", "assert.monster_intangible <spot> <yes|no>",
                                 &assert_intangible_command);
    engine_api::register_command(app, "assert.monster_relocated", "assert.monster_relocated <spot> <ticks>",
                                 &assert_relocated_command);
    engine_api::register_command(app, "assert.monster_releases", "assert.monster_releases <spot> <ticks...>",
                                 &assert_releases_command);
    engine_api::register_command(app, "assert.monster_crystals", "assert.monster_crystals <spot> <count>",
                                 &assert_crystals_command);
    engine_api::register_command(app, "assert.monster_shockwave", "assert.monster_shockwave <spot> <shown|gone>",
                                 &assert_shockwave_command);
    engine_api::register_command(app, "assert.monster_special", "assert.monster_special <spot> <index>",
                                 &assert_special_command);
    engine_api::register_command(app, "monsters.special_cooldown", "monsters.special_cooldown <spot> <index> <seconds>",
                                 &special_cooldown_command);
    engine_api::register_command(app, "assert.monster_projectiles", "assert.monster_projectiles <spot> <count>",
                                 &assert_projectiles_command);
}

}  // namespace

void install_monsters(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    engine_api::World& world = app.world();
    const std::vector<std::string> problems = world.init_resource<MonstersConfig>().problems();
    if (!problems.empty()) {
        std::string text = "invalid MonstersConfig:";
        for (const std::string& problem : problems) {
            text += "\n" + problem;
        }
        throw engine_api::FatalError(text);
    }
    world.init_resource<engine_api::VisualEffects>();
    world.init_resource<engine_api::SoundEvents>();
    world.init_resource<SpotLives>();
    world.init_resource<AreaGrids>();
    world.init_resource<HeardMonsters>();
    engine_api::register_net_state<Monster>(world);
    engine_api::register_net_state<MonsterMark>(world);
    add_commands(app);
    add_systems(app);
    install_monster_looks(app);
}

}  // namespace retreat::modules_monsters
