// The shared rules of the gameplay contract. Replaces the Rust tests of the same rules in
// crates/retreat_gameplay_api/tests/gameplay_api/main.rs and the unit tests of health.rs, social.rs and wallet.rs.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/interaction.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/kill_log.hpp"
#include "retreat_gameplay_api/match_state.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/roster.hpp"
#include "retreat_gameplay_api/score.hpp"
#include "retreat_gameplay_api/social.hpp"
#include "retreat_gameplay_api/sound.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_gameplay_api/wallet.hpp"

namespace retreat::gameplay_api {
namespace {

PlayerId player(std::uint32_t id) {
    return PlayerId{.value = id};
}

TEST(GameplayHealth, DamageRemovesHitPointsAndKillsExactlyOnce) {
    Health health = Health::full(100);
    EXPECT_EQ(health.apply_damage(60), (DamageOutcome{.applied = 60, .killed = false}));
    EXPECT_EQ(health.apply_damage(60), (DamageOutcome{.applied = 40, .killed = true}));
    EXPECT_FALSE(health.is_alive());
    EXPECT_EQ(health.apply_damage(60), (DamageOutcome{.applied = 0, .killed = false}));
    health.restore();
    EXPECT_EQ(health.current(), 100U);
    EXPECT_EQ(health.max(), 100U);
}

TEST(GameplayHealth, ZeroDamageDoesNothingAndNobodyIsBornDead) {
    Health health = Health::full(0);
    EXPECT_TRUE(health.is_alive());
    EXPECT_FALSE(health.apply_damage(0).killed);
}

TEST(GameplayHealth, ANewMaximumKeepsTheMissingPoints) {
    Health health = Health::full(100);
    health.apply_damage(30);
    health.set_max(150);
    EXPECT_EQ(health.current(), 120U);
    health.set_max(20);
    EXPECT_EQ(health.current(), 1U);
    health.apply_damage(5);
    health.set_max(80);
    EXPECT_FALSE(health.is_alive());
}

TEST(GameplayHealth, HealingStopsAtFullAndDoesNotRevive) {
    Health health = Health::full(100);
    health.apply_damage(70);
    EXPECT_EQ(health.heal(50), 50U);
    EXPECT_EQ(health.heal(50), 20U);
    health.apply_damage(100);
    EXPECT_EQ(health.heal(50), 0U);
}

struct Line {
    std::uint32_t id;
    std::int32_t points;
    std::uint32_t deaths;
};

Scoreboard board(const std::vector<Line>& lines) {
    Scoreboard result;
    for (const Line& line : lines) {
        ScoreEntry& entry = result.entry_mut(player(line.id));
        entry.points = line.points;
        entry.deaths = line.deaths;
    }
    return result;
}

TEST(GameplayScore, StandingsRankByPointsThenDeathsThenId) {
    std::vector<std::uint32_t> order;
    for (const ScoreEntry& entry : board({{.id = 3, .points = 2, .deaths = 0},
                                          {.id = 1, .points = 5, .deaths = 4},
                                          {.id = 2, .points = 5, .deaths = 1},
                                          {.id = 0, .points = 2, .deaths = 0}})
                                       .standings()) {
        order.push_back(entry.player.value);
    }
    EXPECT_EQ(order, (std::vector<std::uint32_t>{2, 1, 0, 3}));
}

TEST(GameplayScore, TheWinnerNeedsStrictlyTheMostPoints) {
    EXPECT_EQ(Scoreboard{}.winner(), std::nullopt);
    EXPECT_EQ(board({{.id = 4, .points = -1, .deaths = 1}}).winner(), player(4));
    EXPECT_EQ(board({{.id = 1, .points = 3, .deaths = 0}, {.id = 2, .points = 4, .deaths = 9}}).winner(), player(2));
    EXPECT_EQ(board({{.id = 1, .points = 3, .deaths = 0}, {.id = 2, .points = 3, .deaths = 2}}).winner(), std::nullopt);
}

TEST(GameplayScore, EntriesAreUniqueAndRemovable) {
    Scoreboard result = board({{.id = 1, .points = 1, .deaths = 0}});
    ++result.entry_mut(player(1)).kills;
    EXPECT_EQ(result.standings().size(), 1U);
    ASSERT_NE(result.entry(player(1)), nullptr);
    EXPECT_EQ(result.entry(player(1))->kills, 1U);
    result.remove(player(1));
    EXPECT_EQ(result.entry(player(1)), nullptr);
}

TEST(GameplayMatch, OnlyAFinishedMatchStopsCombat) {
    EXPECT_TRUE(MatchState{.phase = MatchPhase::running(1)}.allows_combat());
    EXPECT_FALSE(MatchState{.phase = MatchPhase::finished(std::nullopt, 1)}.allows_combat());
}

TEST(GameplayTime, SecondsBecomeWholeTicksRoundedUp) {
    constexpr auto tick = engine_api::default_fixed_timestep_ns;
    EXPECT_EQ(ticks_from_seconds(3.0F, tick), 192U);
    EXPECT_EQ(ticks_from_seconds(0.15F, tick), 10U);
    EXPECT_EQ(ticks_from_seconds(0.001F, tick), 1U);
    for (const float nothing : {0.0F, -1.0F, std::nanf("")}) {
        EXPECT_EQ(ticks_from_seconds(nothing, tick), 0U);
    }
}

TEST(GameplayPlayer, PlayersAreNamedFromTheirId) {
    EXPECT_EQ(player_entity_name(player(7)), "player_7");
}

TEST(GameplayKillLog, KeepsTheLatestDeathsAndNumbersThemOn) {
    KillLog log;
    for (std::uint32_t victim = 0; victim <= max_players; ++victim) {
        log.push(player(victim), std::nullopt);
    }
    ASSERT_EQ(log.entries().size(), max_players);
    EXPECT_EQ(log.entries().front().number, 1U);
    log.clear();
    log.push(player(1), player(2));
    EXPECT_EQ(log.entries().front().number, max_players + 1);
    EXPECT_EQ(log.next_number(), max_players + 2);
}

TEST(GameplayRoster, PlayersTakeTheirNameAndColorInTurn) {
    EXPECT_EQ(PlayerRoster{}.entries.size(), max_players);
    const engine_api::SrgbColor black{0.0F, 0.0F, 0.0F};
    const PlayerRoster roster{
        .entries = {{.name = "Ada", .color = black}, {.name = "Bo", .color = engine_api::SrgbColor::white()}}};
    EXPECT_EQ(roster.name(player(3)), "Bo");
    EXPECT_EQ(roster.color(player(2)), black);
    EXPECT_FALSE(PlayerRoster{.entries = {}}.validate().has_value());
}

TEST(GameplaySound, ACueBecomesAPositionalEventAndOthersSoundInThePast) {
    const SoundCue cue{.path = "sounds/a.wav", .volume = 0.5F};
    const auto event = cue.event("a/1", Vec3{1.0F, 0.0F, 0.0F}, engine_api::EffectTime::Present);
    ASSERT_TRUE(event.at.has_value());
    EXPECT_EQ(event.volume, 0.5F);
    EXPECT_EQ(event.at.value_or(engine_api::SoundPosition{}).position.x, 1.0F);
    EXPECT_FALSE(cue.event("a/2", std::nullopt, engine_api::EffectTime::Present).at.has_value());
    const engine_api::NetLocalClient client{.client_id = 1};
    EXPECT_EQ(event_time(client, player(1)), engine_api::EffectTime::Present);
    EXPECT_EQ(event_time(client, player(2)), engine_api::EffectTime::RemoteView);
    EXPECT_EQ(event_time(engine_api::NetLocalClient{}, player(2)), engine_api::EffectTime::Present);
    const std::optional<SoundCue> none;
    const std::optional<SoundCue> good = cue;
    const std::optional<SoundCue> loud = SoundCue{.path = "a.wav", .volume = 3.0F};
    const std::vector<const std::optional<SoundCue>*> fine = {&none, &good};
    const std::vector<const std::optional<SoundCue>*> bad = {&loud};
    EXPECT_TRUE(validate_cues(fine).has_value());
    EXPECT_FALSE(validate_cues(bad).has_value());
}

const WeaponKind rifle = WeaponKind::Rifle;

ItemDefinition kit() {
    return {.id = {.value = "health_kit"}, .name = "Health kit", .kind = ItemKind::heal(50), .max_count = 3};
}

ItemDefinition rounds() {
    return {.id = {.value = "rounds"}, .name = "Rounds", .kind = ItemKind::ammo(rifle), .max_count = 90};
}

TEST(GameplayItems, AnInventoryHoldsOneStackPerItemUpToItsLimits) {
    Inventory inventory(1);
    EXPECT_EQ(inventory.add(kit(), 2), 2U);
    EXPECT_EQ(inventory.add(kit(), 5), 1U);
    EXPECT_EQ(inventory.room_for(kit()), 0U);
    EXPECT_EQ(inventory.room_for(rounds()), 0U) << "no free slot";
    EXPECT_EQ(inventory.take(kit().id, 5), 3U);
    EXPECT_TRUE(inventory.stacks().empty());
    EXPECT_EQ(inventory.add(rounds(), 100), 90U);
    EXPECT_EQ(inventory.clear().size(), 1U);
}

TEST(GameplayItems, WithoutAnInventoryOrAnItemAmmunitionIsUnlimitedAndWeaponsAreCarried) {
    const ItemCatalog catalog{.items = {rounds(),
                                        {.id = {.value = "launcher"},
                                         .name = "Rocket launcher",
                                         .kind = ItemKind::weapon_of(WeaponKind::Launcher),
                                         .max_count = 1}}};
    EXPECT_EQ(reserve_of(nullptr, catalog, rifle), std::nullopt);
    EXPECT_TRUE(owns_weapon(nullptr, catalog, WeaponKind::Launcher));
    Inventory inventory(4);
    EXPECT_FALSE(owns_weapon(&inventory, catalog, WeaponKind::Launcher));
    EXPECT_TRUE(owns_weapon(&inventory, catalog, rifle)) << "no such item";
    EXPECT_EQ(reserve_of(&inventory, catalog, rifle), 0U);
    EXPECT_EQ(reserve_of(&inventory, catalog, WeaponKind::Launcher), std::nullopt);
    inventory.add(rounds(), 40);
    AmmoSource source{.inventory = &inventory, .catalog = &catalog, .weapon = rifle};
    EXPECT_EQ(source.take(30), 30U);
    EXPECT_EQ(source.take(30), 10U);
    EXPECT_EQ(source.reserve(), 0U);
    AmmoSource unlimited{.inventory = nullptr, .catalog = &catalog, .weapon = rifle};
    EXPECT_EQ(unlimited.take(30), 30U);
}

TEST(GameplayItems, ACatalogNamesEachThingOnce) {
    EXPECT_TRUE((ItemCatalog{.items = {kit(), rounds()}}.validate().has_value()));
    EXPECT_FALSE((ItemCatalog{.items = {kit(), kit()}}.validate().has_value()));
    ItemDefinition more = rounds();
    more.id.value = "more";
    EXPECT_FALSE((ItemCatalog{.items = {rounds(), more}}.validate().has_value()));
    ItemDefinition nothing = kit();
    nothing.max_count = 0;
    EXPECT_FALSE((ItemCatalog{.items = {nothing}}.validate().has_value()));
}

TEST(GameplaySocial, OnlyMembersOfOnePartyAreInTheSameParty) {
    const std::optional<PartyMember> one = PartyMember{.party = 1};
    const std::optional<PartyMember> two = PartyMember{.party = 2};
    EXPECT_TRUE(same_party(one, one));
    EXPECT_FALSE(same_party(one, two));
    EXPECT_FALSE(same_party(one, std::nullopt));
    EXPECT_FALSE(same_party(std::nullopt, std::nullopt));
}

TEST(GameplayWallet, ASpotIsNearWithinItsRadiusOfItsKindOnly) {
    const ServiceSpots spots{.spots = {{.kind = "deposit", .position = {5.0F, 0.0F, 0.0F}, .radius = 2.0F}}};
    EXPECT_TRUE(spots.near("deposit", {6.5F, 1.0F, 0.5F}));
    EXPECT_FALSE(spots.near("deposit", {8.0F, 0.0F, 0.0F}));
    EXPECT_FALSE(spots.near("town_chest", {5.0F, 0.0F, 0.0F}));
}

}  // namespace
}  // namespace retreat::gameplay_api
