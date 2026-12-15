// The module preview of monsters: three kinds on the sandbox floor (a rat that bites, a spitter that throws globs and
// backs away, a mole that marks the ground and burrows to it), one dungeon area round the origin, and a stand-in
// player that a script places (`preview.player <name> <x> <z>`, `preview.place <name> <x> <z>`): there is no
// character or health module here, so a bite is proven by `assert.monster_bite`, not by lost hit points.
#include <expected>
#include <string>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/loot.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_monsters/module.hpp"
#include "retreat_preview/preview.hpp"

namespace retreat::preview {
namespace {

using engine_api::CommandArgs;
using engine_api::CommandOutcome;
using engine_api::CommandResult;
using modules_monsters::MonsterKind;

MonsterKind rat() {
    MonsterKind kind;
    kind.id = "rat";
    kind.name = "Rat";
    kind.health = 20;
    kind.speed = 2.5F;
    kind.notice_radius = 9.0F;
    kind.leash_radius = 16.0F;
    kind.attack = {.damage = 6, .reach = 1.5F, .arc_degrees = 90.0F, .windup_seconds = 0.4F, .recover_seconds = 0.6F};
    kind.respawn_seconds = 5.0F;
    kind.color = {0.55F, 0.4F, 0.3F};
    kind.scale = 0.8F;
    return kind;
}

MonsterKind spitter() {
    MonsterKind kind = rat();
    kind.id = "spitter";
    kind.name = "Spitter";
    kind.notice_radius = 14.0F;
    kind.speed = 1.6F;
    kind.attack = {.damage = 7, .reach = 11.0F, .arc_degrees = 0.0F, .windup_seconds = 0.5F, .recover_seconds = 0.5F};
    kind.ranged = modules_monsters::MonsterRanged{.keep_distance = 4.0F,
                                                  .back_speed = 0.8F,
                                                  .projectile = {.muzzle_forward = 0.375F,
                                                                 .muzzle_height = 0.14F,
                                                                 .launch_pitch_degrees = 2.0F,
                                                                 .speed = 9.0F,
                                                                 .radius = 0.09F,
                                                                 .flight = 14.0F,
                                                                 .color = {0.65F, 0.95F, 0.25F},
                                                                 .glow = 2.5F}};
    kind.color = {0.3F, 0.5F, 0.3F};
    return kind;
}

MonsterKind mole() {
    MonsterKind kind = rat();
    kind.id = "mole";
    kind.name = "Mole";
    kind.notice_radius = 12.0F;
    kind.color = {0.4F, 0.35F, 0.45F};
    modules_monsters::MonsterSpecial special;
    special.damage = 14;
    special.min_range = 3.0F;
    special.max_range = 10.0F;
    special.hit_seconds = 2.0F;
    special.recover_seconds = 1.2F;
    special.cooldown_seconds = {6.0F, 6.0F};
    special.radius = 1.8F;
    special.telegraph = {.color = {0.45F, 0.32F, 0.2F},
                         .opacity = 0.3F,
                         .rim = 0.12F,
                         .cracks = 5,
                         .crack_color = {1.0F, 0.45F, 0.12F},
                         .crack_glow = 1.5F,
                         .crack_width = 0.06F};
    special.relocate = modules_monsters::MonsterRelocate{.move_at = 1.3F, .intangible_from = 1.3F, .intangible_until = 1.8F};
    kind.specials = {special};
    return kind;
}

CommandResult place_player(engine_api::World& world, const CommandArgs& args, bool create) {
    const auto x = args.parse<float>(1, "x");
    const auto z = args.parse<float>(2, "z");
    if (args.rest(0).empty() || !x || !z) {
        return std::unexpected(!x ? x.error() : (!z ? z.error() : args.failure("a player name is needed")));
    }
    const std::string name(args.rest(0)[0]);
    std::optional<engine_api::Entity> body;
    if (const auto found = world.find_by_name(name)) {
        body = *found;
    }
    if (create) {
        const auto spawned = world.spawn_named(name);
        if (!spawned) {
            return std::unexpected(args.failure("could not create the player " + name));
        }
        body = *spawned;
        world.add<gameplay_api::PlayerId>(*body, gameplay_api::PlayerId{.value = 0});
        world.add<gameplay_api::Health>(*body, gameplay_api::Health::full(100));
        world.add<gameplay_api::CombatFaction>(*body, gameplay_api::CombatFaction::player());
    }
    if (!body) {
        return std::unexpected(args.failure("there is no preview player " + name));
    }
    world.add<engine_api::Transform>(*body, engine_api::Transform{.translation = {*x, 0.9F, *z}});
    return CommandOutcome::proceed();
}

CommandResult player_command(engine_api::World& world, const CommandArgs& args) {
    return place_player(world, args, true);
}

CommandResult place_command(engine_api::World& world, const CommandArgs& args) {
    return place_player(world, args, false);
}

}  // namespace

void preview_monsters(engine_api::App& app) {
    gameplay_api::ItemBase gold;
    gold.id = "gold";
    gold.name = "Gold";
    gold.size = {1, 1};
    gold.max_stack = 100;
    gameplay_api::GridItemCatalog catalog;
    catalog.bases.push_back(gold);
    catalog.rarities.push_back(gameplay_api::ItemRarity{
        .id = "common", .name = "Common", .weight = 1, .affixes = {0, 0}, .color = {1.0F, 1.0F, 1.0F}});
    app.insert_resource(catalog);
    app.insert_resource(gameplay_api::LootTables{
        .tables = {gameplay_api::LootTable{.id = "rat", .items = {0, 0}, .gold = {5, 5}, .bases = {}}},
        .gold_base = "gold"});
    app.insert_resource(modules_monsters::MonstersConfig{.kinds = {rat(), spitter(), mole()}});
    app.insert_resource(gameplay_api::MonsterSpots{
        .spots = {gameplay_api::MonsterSpot{.name = "rat", .kind = "rat", .feet = {-6.0F, 0.0F, -6.0F}, .yaw = 0.0F},
                  gameplay_api::MonsterSpot{.name = "spitter", .kind = "spitter", .feet = {0.0F, 0.0F, -9.0F}, .yaw = 0.0F},
                  gameplay_api::MonsterSpot{.name = "mole", .kind = "mole", .feet = {6.0F, 0.0F, -6.0F}, .yaw = 0.0F}}});
    app.insert_resource(gameplay_api::MapAreas{
        .areas = {gameplay_api::Area{.id = gameplay_api::AreaId{"dungeon"},
                                     .name = "Dungeon",
                                     .rules = gameplay_api::AreaRules{.safe = false, .pvp = true, .tier = 1, .max_entry_level = std::nullopt},
                                     .min = {-40.0F, -40.0F},
                                     .max = {40.0F, 40.0F},
                                     .home = true}}});
    modules_monsters::install_monsters(app);
    engine_api::register_command(app, "preview.player", "preview.player <name> <x> <z>", &player_command);
    engine_api::register_command(app, "preview.place", "preview.place <name> <x> <z>", &place_command);
}

}  // namespace retreat::preview
