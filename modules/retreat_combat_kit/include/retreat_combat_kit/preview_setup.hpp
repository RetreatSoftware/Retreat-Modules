// The stage of the combat modules' previews (melee, ranged, abilities): a hero (the solo player: a box with the
// character components) and training dummies (fixed boxes the casts can hit), plus the demo catalog of weapons. Used
// only by `modules/retreat_module_<id>/preview/preview.cpp`; no game code. Installing it twice is a no-op, so a run
// that selects several combat modules gets one stage.
//
// Commands: `preview.hero <id> [stamina] [mana]` (player `player_<id>`, solo player, at (12, 12), looking down -Z),
// `preview.dummy <name> <x> <y> <z>` (a monster, 1000 hit points), `preview.arm <base id>` (puts that weapon or shield
// of the demo catalog on the hero), `assert.preview_hits <count> <amount>` (hit requests seen and their points in
// total).
#pragma once

#include <format>
#include <string>

#include "retreat_combat_kit/testing.hpp"
#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/schedule.hpp"

namespace retreat::combat_kit::preview {

// What the stage has seen (a resource; also its "installed" mark).
// The hero stands at (stage_x, stage_z), away from the sandbox cube at the origin, which would block every cast.
inline constexpr float stage_x = 12.0F;
inline constexpr float stage_z = 12.0F;

struct PreviewHits {
    std::uint32_t requested = 0;
    std::uint32_t amount = 0;
};

inline gameplay_api::ItemBase demo_weapon(const char* id, gameplay_api::WeaponStyle style, std::uint32_t damage,
                                          float seconds, float reach, std::uint32_t cost) {
    gameplay_api::ItemBase base;
    base.id = id;
    base.name = id;
    base.size = {1, 3};
    base.slots = {gameplay_api::EquipSlot::MainHand};
    base.two_handed = style != gameplay_api::WeaponStyle::OneHanded;
    base.max_stack = 1;
    base.weapon = gameplay_api::WeaponProfile{
        .style = style, .damage = damage, .attack_seconds = seconds, .reach = reach, .cost = cost};
    return base;
}

inline gameplay_api::GridItemCatalog demo_catalog() {
    gameplay_api::GridItemCatalog catalog;
    gameplay_api::ItemBase shield;
    shield.id = "shield";
    shield.name = "Shield";
    shield.size = {2, 2};
    shield.slots = {gameplay_api::EquipSlot::OffHand};
    shield.max_stack = 1;
    shield.shield = true;
    catalog.bases = {demo_weapon("sword", gameplay_api::WeaponStyle::OneHanded, 12, 0.6F, 2.2F, 5),
                     demo_weapon("axe", gameplay_api::WeaponStyle::TwoHanded, 20, 1.0F, 2.2F, 15),
                     demo_weapon("bow", gameplay_api::WeaponStyle::Bow, 10, 0.5F, 30.0F, 8),
                     demo_weapon("staff", gameplay_api::WeaponStyle::Staff, 10, 0.5F, 30.0F, 12), shield};
    gameplay_api::ItemRarity common;
    common.id = "common";
    common.name = "Common";
    common.weight = 1;
    catalog.rarities = {common};
    return catalog;
}

inline void count_preview_hits(engine_api::World& world) {
    auto& hits = world.resource<PreviewHits>();
    for (const auto& hit : gameplay_api::read_messages<gameplay_api::HitRequested>(world)) {
        ++hits.requested;
        hits.amount += hit.amount;
    }
}

inline engine_api::CommandResult hero_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    const auto id = args.parse<std::uint32_t>(0, "player");
    if (!id) {
        return std::unexpected(id.error());
    }
    const auto stamina = args.rest(1).empty() ? std::expected<std::uint32_t, engine_api::CommandError>(100U)
                                              : args.parse<std::uint32_t>(1, "stamina");
    const auto mana = args.rest(2).empty() ? std::expected<std::uint32_t, engine_api::CommandError>(100U)
                                           : args.parse<std::uint32_t>(2, "mana");
    if (!stamina || !mana) {
        return std::unexpected(!stamina ? stamina.error() : mana.error());
    }
    const gameplay_api::PlayerId player{.value = *id};
    const auto body = world.spawn_named(gameplay_api::player_entity_name(player));
    if (!body) {
        return std::unexpected(args.failure("that player already exists"));
    }
    world.add<gameplay_api::PlayerId>(*body, player);
    world.add<gameplay_api::PlayingCharacter>(
        *body, gameplay_api::PlayingCharacter{
                   .id = {.value = std::format("hero-{}", *id)}, .name = "Hero", .account = {.value = "hero"}});
    world.add<engine_api::Transform>(*body, engine_api::Transform{.translation = {stage_x, 0.9F, stage_z}});
    world.add<engine_api::BoxVisual>(*body,
                                     engine_api::BoxVisual{.size = {0.5F, 1.8F, 0.5F}, .color = {0.3F, 0.5F, 0.9F}});
    world.add<gameplay_api::Health>(*body, gameplay_api::Health::full(100));
    world.add<gameplay_api::CombatFaction>(*body, gameplay_api::CombatFaction::player());
    world.add<gameplay_api::Vitals>(*body, gameplay_api::Vitals::full(*stamina, *mana));
    world.resource<gameplay_api::SoloPlayer>().player = player;
    return engine_api::CommandOutcome::proceed();
}

inline engine_api::CommandResult dummy_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto count = args.expect_count(4); !count) {
        return std::unexpected(count.error());
    }
    const auto name = args.parse<std::string>(0, "name");
    const auto x = args.parse<float>(1, "x");
    const auto y = args.parse<float>(2, "y");
    const auto z = args.parse<float>(3, "z");
    if (!name || !x || !y || !z) {
        return std::unexpected(!name ? name.error() : (!x ? x.error() : (!y ? y.error() : z.error())));
    }
    const auto body = world.spawn_named(*name);
    if (!body) {
        return std::unexpected(args.failure(std::format("an entity named `{}` already exists", *name)));
    }
    world.add<engine_api::Transform>(*body, engine_api::Transform{.translation = {*x, *y, *z}});
    world.add<engine_api::PhysicsBody>(
        *body, engine_api::PhysicsBody{.kind = engine_api::PhysicsBodyKind::Fixed,
                                       .shape = engine_api::PhysicsShape::cuboid({0.4F, 0.9F, 0.3F})});
    world.add<engine_api::BoxVisual>(*body,
                                     engine_api::BoxVisual{.size = {0.8F, 1.8F, 0.6F}, .color = {0.8F, 0.25F, 0.2F}});
    world.add<gameplay_api::Health>(*body, gameplay_api::Health::full(1000));
    world.add<gameplay_api::CombatFaction>(*body, gameplay_api::CombatFaction::monster());
    return engine_api::CommandOutcome::proceed();
}

inline engine_api::CommandResult arm_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto base_id = args.parse<std::string>(0, "base id");
    if (!base_id) {
        return std::unexpected(base_id.error());
    }
    const auto* base = world.resource<gameplay_api::GridItemCatalog>().base(*base_id);
    if (base == nullptr || base->slots.empty()) {
        return std::unexpected(args.failure(std::format("`{}` is not in the demo catalog", *base_id)));
    }
    const auto solo = world.resource<gameplay_api::SoloPlayer>().player;
    if (!solo) {
        return std::unexpected(args.failure("run preview.hero first"));
    }
    // `equip` numbers an item by its slot, so what is worn there now leaves first.
    if (const auto worn =
            world.find_by_name(std::format("item_{}", gameplay_api::equip_slot_index(base->slots.front()) + 1ULL))) {
        world.despawn(*worn);
    }
    testing::equip(world, {.value = std::format("hero-{}", solo->value)}, *solo, *base_id, base->slots.front());
    return engine_api::CommandOutcome::proceed();
}

inline engine_api::CommandResult assert_hits_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto requested = args.parse<std::uint32_t>(0, "count");
    const auto amount = args.parse<std::uint32_t>(1, "amount");
    if (!requested || !amount) {
        return std::unexpected(!requested ? requested.error() : amount.error());
    }
    const auto& hits = world.resource<PreviewHits>();
    if (hits.requested != *requested || hits.amount != *amount) {
        return std::unexpected(args.failure(std::format("{} hit requests of {} points in total, expected {} of {}",
                                                        hits.requested, hits.amount, *requested, *amount)));
    }
    return engine_api::CommandOutcome::proceed();
}

// Installs the stage once: the commands, the hit counter and the demo catalog (unless the game made its own).
inline void install_combat_stage(engine_api::App& app) {
    engine_api::World& world = app.world();
    if (world.try_resource<PreviewHits>() != nullptr) {
        return;
    }
    world.init_resource<PreviewHits>();
    world.init_resource<gameplay_api::SoloPlayer>();
    if (world.try_resource<gameplay_api::GridItemCatalog>() == nullptr) {
        world.insert_resource(demo_catalog());
    }
    engine_api::register_command(app, "preview.hero", "preview.hero <id> [stamina] [mana]", &hero_command);
    engine_api::register_command(app, "preview.dummy", "preview.dummy <name> <x> <y> <z>", &dummy_command);
    engine_api::register_command(app, "preview.arm", "preview.arm <base id>", &arm_command);
    engine_api::register_command(app, "assert.preview_hits", "assert.preview_hits <count> <amount>",
                                 &assert_hits_command);
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("preview.count_hits", &count_preview_hits, {}, {},
                                           {std::string(gameplay_api::gameplay_rewards_set)}));
}

}  // namespace retreat::combat_kit::preview
