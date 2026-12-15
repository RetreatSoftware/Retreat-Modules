// Replaces the tests of `tests/ranged/main.rs`: ranged with a stand-in caster that says a projectile's ball meets the
// rat when the rat lies on its path within the step.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "retreat_combat_kit/testing.hpp"
#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/physics_queries.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/attack_timing.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_gameplay_api/shown_actions.hpp"
#include "retreat_gameplay_api/stats.hpp"
#include "retreat_module_ranged/module.hpp"

namespace retreat::modules_ranged {
namespace {

namespace api = engine_api;
using gameplay_api::Vec3;

struct Hit {
    api::Entity target;
    std::uint32_t amount;
    gameplay_api::HitKind kind;
};
struct Hits {
    std::vector<Hit> list;
};

void collect(api::World& world) {
    for (const auto& hit : gameplay_api::read_messages<gameplay_api::HitRequested>(world)) {
        world.resource<Hits>().list.push_back({.target = hit.target, .amount = hit.amount, .kind = hit.kind});
    }
}

// Meets the rat (radius 0.4) when it is within the step, close to the line of flight.
std::optional<api::CastHit> on_path(api::World& world, const api::ShapeCast& cast) {
    const auto rat = world.find_by_name("rat");
    if (!rat) {
        return std::nullopt;
    }
    const Vec3 at = world.get<const api::Transform>(*rat).translation;
    const float along = coresdk_math::dot(at - cast.origin, cast.direction);
    const float off = coresdk_math::length(cast.origin + cast.direction * along - at);
    const float distance = std::max(along - 0.4F, 0.0F);
    if (along >= 0.0F && distance <= cast.max_distance && off < 0.5F) {
        return api::CastHit{
            .entity = *rat, .name = "rat", .distance = distance, .point = at, .normal = {0.0F, 1.0F, 0.0F}};
    }
    return std::nullopt;
}

std::optional<api::CastHit> no_ray(api::World&, const api::RayCast&) {
    return std::nullopt;
}

gameplay_api::ItemBase weapon(const char* id, gameplay_api::WeaponStyle style, std::uint32_t cost) {
    gameplay_api::ItemBase base;
    base.id = id;
    base.name = id;
    base.size = {1, 3};
    base.slots = {gameplay_api::EquipSlot::MainHand};
    base.two_handed = true;
    base.max_stack = 1;
    base.weapon =
        gameplay_api::WeaponProfile{.style = style, .damage = 10, .attack_seconds = 0.5F, .reach = 30.0F, .cost = cost};
    return base;
}

gameplay_api::GridItemCatalog catalog() {
    gameplay_api::GridItemCatalog result;
    result.bases = {weapon("bow", gameplay_api::WeaponStyle::Bow, 8),
                    weapon("staff", gameplay_api::WeaponStyle::Staff, 12)};
    gameplay_api::ItemRarity common;
    common.id = "common";
    common.name = "Common";
    common.weight = 1;
    result.rarities = {common};
    return result;
}

class RangedApp {
public:
    explicit RangedApp(const char* held, const RangedConfig& config = {}) {
        app.insert_resource(config);
        app.insert_resource(catalog());
        app.insert_resource(api::PhysicsCaster{.ray = &no_ray, .shape = &on_path});
        install_ranged(app);
        app.world().init_resource<Hits>();
        app.add_system(api::Schedule::FixedUpdate,
                       api::system_desc("test.collect", &collect, {std::string(gameplay_api::gameplay_act_set)}));
        EXPECT_TRUE(app.finish().has_value());
        api::World& world = app.world();
        ada = world.spawn_named("ada").value_or(api::Entity{});
        world.add<gameplay_api::PlayerId>(ada, gameplay_api::PlayerId{.value = 0});
        world.add<gameplay_api::PlayingCharacter>(
            ada, gameplay_api::PlayingCharacter{.id = {.value = "ada-1"}, .name = "Ada", .account = {.value = "ada"}});
        world.add<api::Transform>(ada, api::Transform{.translation = {0.0F, 1.0F, 0.0F}});
        world.add<gameplay_api::Health>(ada, gameplay_api::Health::full(100));
        world.add<gameplay_api::CombatFaction>(ada, gameplay_api::CombatFaction{});
        world.add<gameplay_api::Vitals>(ada, gameplay_api::Vitals::full(20, 20));
        gameplay_api::CharacterStats stats{};
        stats.ranged_power = 200;
        stats.spell_power = 100;
        world.add<gameplay_api::CharacterStats>(ada, stats);
        rat = world.spawn_named("rat").value_or(api::Entity{});
        world.add<api::Transform>(rat, api::Transform{.translation = {0.0F, 1.3F, -10.0F}});
        world.add<gameplay_api::Health>(rat, gameplay_api::Health::full(20));
        world.add<gameplay_api::CombatFaction>(
            rat, gameplay_api::CombatFaction{.kind = gameplay_api::CombatFaction::Kind::Monster});
        combat_kit::testing::equip(world, {.value = "ada-1"}, gameplay_api::PlayerId{.value = 0}, held,
                                   gameplay_api::EquipSlot::MainHand);
        tick();
    }
    void tick(std::uint32_t count = 1) {
        for (std::uint32_t index = 0; index < count; ++index) {
            app.run_fixed_tick();
        }
    }
    [[nodiscard]] std::string error_of(const std::string& line) {
        const auto result = api::run_command_line(app.world(), line);
        return result ? std::string() : result.error().message;
    }
    void ok(const std::string& line) {
        EXPECT_EQ(error_of(line), "") << line;
    }
    // Runs a line as player 0's input, as the server does (no tick).
    void send(const std::string& line) {
        app.world().resource<api::NetCommandSender>().client_id = 0;
        ok(line);
        app.world().resource<api::NetCommandSender>().client_id.reset();
    }
    [[nodiscard]] const std::vector<Hit>& hits() {
        return app.world().resource<Hits>().list;
    }
    [[nodiscard]] std::uint32_t stamina() {
        return app.world().get<const gameplay_api::Vitals>(ada).stamina();
    }
    // The (sound id, file) pairs asked for since the last call.
    [[nodiscard]] std::vector<std::pair<std::string, std::string>> heard() {
        std::vector<std::pair<std::string, std::string>> result;
        auto& requests = app.world().resource<api::SoundEvents>().requests;
        result.reserve(requests.size());
        for (const auto& event : requests) {
            result.emplace_back(event.id, event.path);
        }
        requests.clear();
        return result;
    }
    void release_at_sixty_percent() {
        app.world().insert_resource(gameplay_api::AttackTiming{.bow = 0.6F});
    }

    api::App app;
    api::Entity ada{};
    api::Entity rat{};
};

TEST(Ranged, AnArrowFliesToWhatItMeetsAndCostsStamina) {
    RangedApp app("bow");
    app.send("ranged.shoot 0 0");
    app.tick();
    app.ok("assert.ranged_shots ada 1");
    app.ok("assert.projectiles 1");
    EXPECT_EQ(app.stamina(), 12U);
    // 10 m at 45 m/s: well within half a second.
    app.tick(32);
    app.ok("assert.projectiles 0");
    ASSERT_EQ(app.hits().size(), 1U);
    EXPECT_EQ(app.hits()[0].target, app.rat);
    EXPECT_EQ(app.hits()[0].amount, 20U);
    EXPECT_EQ(app.hits()[0].kind, gameplay_api::HitKind::Ranged);
}

TEST(Ranged, AStaffBoltCostsManaAndNothingFliesWithoutIt) {
    RangedApp app("staff");
    app.send("ranged.shoot 0 0");
    app.tick();
    EXPECT_EQ(app.app.world().get<const gameplay_api::Vitals>(app.ada).mana(), 8U);
    app.tick(64);
    app.send("ranged.shoot 0 0");
    app.tick();
    app.ok("assert.ranged_shots ada 1");
    app.tick(64);
    ASSERT_EQ(app.hits().size(), 1U);
    EXPECT_EQ(app.hits()[0].amount, 10U);
    EXPECT_EQ(app.hits()[0].kind, gameplay_api::HitKind::Spell);
}

TEST(Ranged, AShotIntoNothingEndsAtItsReach) {
    RangedApp app("bow");
    app.send("ranged.shoot 3.14159 0");
    app.tick(80);
    app.ok("assert.projectiles 0");
    EXPECT_TRUE(app.hits().empty());
}

RangedConfig cues() {
    RangedConfig config;
    config.bow_sound = gameplay_api::SoundCue{.path = "sounds/bow.wav", .volume = 0.5F};
    config.bolt_sound = gameplay_api::SoundCue{.path = "sounds/bolt.wav", .volume = 0.5F};
    return config;
}

TEST(Ranged, ABowShotAndABoltEachHaveTheirSoundOnce) {
    struct Case {
        const char* held;
        const char* file;
        const char* what;
    };
    for (const Case& test : {Case{.held = "bow", .file = "sounds/bow.wav", .what = "bow"},
                             Case{.held = "staff", .file = "sounds/bolt.wav", .what = "bolt"}}) {
        RangedApp app(test.held, cues());
        app.tick();
        EXPECT_TRUE(app.heard().empty());
        app.send("ranged.shoot 3.14159 0");
        app.tick();
        const std::vector<std::pair<std::string, std::string>> expected{{std::string(test.what) + "/ada/1", test.file}};
        EXPECT_EQ(app.heard(), expected);
        app.tick(20);
        EXPECT_TRUE(app.heard().empty()) << "a shot is heard once";
        const auto state = app.app.world().get<const RangedState>(app.ada);
        EXPECT_EQ(state.shots, 1U);
        EXPECT_EQ(state.bolts, std::string(test.held) == "staff" ? 1U : 0U);
    }
}

TEST(Ranged, ShotsAreSilentByDefault) {
    RangedApp app("bow");
    app.send("ranged.shoot 3.14159 0");
    app.tick();
    app.ok("assert.ranged_shots ada 1");
    EXPECT_TRUE(app.heard().empty());
}

TEST(Ranged, ATooLoudBoltNamesItsField) {
    RangedConfig config;
    config.bolt_sound = gameplay_api::SoundCue{.path = "sounds/bolt.wav", .volume = 99.0F};
    try {
        const RangedApp app("staff", config);
        FAIL() << "expected a FatalError";
    } catch (const api::FatalError& error) {
        EXPECT_NE(std::string(error.what()).find("invalid RangedConfig: bolt_sound"), std::string::npos)
            << error.what();
    }
}

TEST(Ranged, AShotLeavesAtItsReleaseTimeAndNotBefore) {
    RangedApp app("bow");
    // Released at 0.6 of the bow's attack time: the test bow takes 0.5 s, so 0.3 s = 20 ticks.
    app.release_at_sixty_percent();
    const int delay = static_cast<int>(std::ceil(0.6F * 0.5F * 64.0F));
    app.send("ranged.shoot 0 0");
    app.tick();
    // Paid and drawing (the animation's count rose); nothing flies, nothing counted as shot.
    EXPECT_EQ(app.stamina(), 12U);
    EXPECT_EQ(app.app.world().get<const gameplay_api::ShownActions>(app.ada).attacks, 1U);
    for (int index = 1; index < delay; ++index) {
        app.tick();
        app.ok("assert.projectiles 0");
        app.ok("assert.ranged_shots ada 0");
    }
    app.tick();
    app.ok("assert.projectiles 1");
    app.ok("assert.ranged_shots ada 1");
}

TEST(Ranged, AShooterThatDiesBeforeTheReleaseShootsNothing) {
    RangedApp app("bow");
    app.release_at_sixty_percent();
    app.send("ranged.shoot 0 0");
    app.tick(2);
    auto health = app.app.world().get<const gameplay_api::Health>(app.ada);
    health.apply_damage(1000);
    app.app.world().add<gameplay_api::Health>(app.ada, health);
    app.tick(64);
    app.ok("assert.projectiles 0");
    app.ok("assert.ranged_shots ada 0");
}

TEST(Ranged, AShooterHitBeforeTheReleaseShootsNothing) {
    RangedApp app("bow");
    app.release_at_sixty_percent();
    app.send("ranged.shoot 0 0");
    app.tick(2);
    gameplay_api::write_message(app.app.world(),
                                gameplay_api::HitApplied{.target = app.ada, .amount = 1, .remaining = 99});
    app.tick(64);
    app.ok("assert.projectiles 0");
    app.ok("assert.ranged_shots ada 0");
}

// The hit reaction (the user's rule, 2026-12-09): no shot starts while the contract's HitStun holds, and nothing is
// spent.
TEST(Ranged, NoShotStartsWhileReelingFromAHit) {
    RangedApp app("bow");
    app.app.world().add<gameplay_api::HitStun>(app.ada, gameplay_api::HitStun{.ticks_left = 20});
    app.send("ranged.shoot 0 0");
    app.tick();
    app.ok("assert.ranged_shots ada 0");
    app.ok("assert.projectiles 0");
    EXPECT_EQ(app.stamina(), 20U);
    app.app.world().add<gameplay_api::HitStun>(app.ada, gameplay_api::HitStun{.ticks_left = 0});
    app.send("ranged.shoot 0 0");
    app.tick();
    app.ok("assert.ranged_shots ada 1");
}

}  // namespace
}  // namespace retreat::modules_ranged
