// The party rules (pure) and the module on a server. Ports all tests of
// `crates/retreat_module_party/tests/party/main.rs`, in the same order (an_accepted_invitation_...,
// only_the_leader_invites_..., a_leader_who_leaves_..., only_the_leader_kicks, invitations_expire_...,
// a_character_that_stops_playing_..., members_share_a_party_..., a_refused_request_...,
// the_leader_kicks_and_a_logout_..., a_full_party_refuses_..., the_hud_line_...); the last two tests are new in C++.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_interest.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/ui_grid.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/social.hpp"
#include "retreat_module_party/module.hpp"

namespace retreat::modules_party {
namespace {

using gameplay_api::CharacterId;
using gameplay_api::PartyMember;
using gameplay_api::PlayerId;

[[nodiscard]] CharacterId id(const std::string& name) {
    return CharacterId{.value = name};
}

template <class T>
[[nodiscard]] std::string refusal(const std::expected<T, std::string>& result) {
    return result ? std::string{} : result.error();
}

// ---- The pure party book ----

TEST(PartyBookRules, AnAcceptedInvitationMakesAPartyLedByTheInviter) {
    PartyBook book;
    ASSERT_TRUE(book.invite(id("ada-1"), id("bob-1"), 4, 100).has_value());
    ASSERT_NE(book.invite_for(id("bob-1")), nullptr);
    EXPECT_EQ(book.invite_for(id("bob-1"))->inviter, id("ada-1"));
    const auto party = book.accept(id("bob-1"), 4);
    ASSERT_TRUE(party.has_value());
    const Party* found = book.party_of(id("ada-1"));
    ASSERT_NE(found, nullptr);
    EXPECT_EQ(found->id, *party);
    EXPECT_EQ(found->leader, id("ada-1"));
    EXPECT_EQ(found->members, (std::vector<CharacterId>{id("ada-1"), id("bob-1")}));
    EXPECT_EQ(book.invite_for(id("bob-1")), nullptr);
}

TEST(PartyBookRules, OnlyTheLeaderInvitesAndAFullPartyTakesNobody) {
    PartyBook book;
    ASSERT_TRUE(book.invite(id("ada-1"), id("bob-1"), 2, 100).has_value());
    ASSERT_TRUE(book.accept(id("bob-1"), 2).has_value());
    EXPECT_EQ(refusal(book.invite(id("bob-1"), id("cid-1"), 2, 100)), "only the party's leader invites");
    EXPECT_EQ(refusal(book.invite(id("ada-1"), id("cid-1"), 2, 100)), "the party is full (2)");
    EXPECT_EQ(refusal(book.invite(id("ada-1"), id("ada-1"), 2, 100)), "you cannot invite yourself");
    EXPECT_EQ(refusal(book.invite(id("cid-1"), id("bob-1"), 4, 100)), "they are already in a party");
}

TEST(PartyBookRules, ALeaderWhoLeavesHandsTheLeadOnAndAPartyOfOneEnds) {
    PartyBook book;
    ASSERT_TRUE(book.invite(id("ada-1"), id("bob-1"), 4, 100).has_value());
    ASSERT_TRUE(book.accept(id("bob-1"), 4).has_value());
    ASSERT_TRUE(book.invite(id("ada-1"), id("cid-1"), 4, 100).has_value());
    ASSERT_TRUE(book.accept(id("cid-1"), 4).has_value());
    ASSERT_TRUE(book.leave(id("ada-1")).has_value());
    const Party* party = book.party_of(id("bob-1"));
    ASSERT_NE(party, nullptr);
    EXPECT_EQ(party->leader, id("bob-1"));
    EXPECT_EQ(party->members, (std::vector<CharacterId>{id("bob-1"), id("cid-1")}));
    ASSERT_TRUE(book.kick(id("bob-1"), id("cid-1")).has_value());
    EXPECT_TRUE(book.parties().empty()) << "one member left: the party ended";
    EXPECT_EQ(refusal(book.leave(id("bob-1"))), "you are not in a party");
}

TEST(PartyBookRules, OnlyTheLeaderKicks) {
    PartyBook book;
    ASSERT_TRUE(book.invite(id("ada-1"), id("bob-1"), 4, 100).has_value());
    ASSERT_TRUE(book.accept(id("bob-1"), 4).has_value());
    EXPECT_EQ(refusal(book.kick(id("bob-1"), id("ada-1"))), "only the party's leader removes members");
    EXPECT_EQ(refusal(book.kick(id("ada-1"), id("ada-1"))), "leave the party instead");
}

TEST(PartyBookRules, InvitationsExpireAndLeaveWithTheirCharacters) {
    PartyBook book;
    ASSERT_TRUE(book.invite(id("ada-1"), id("bob-1"), 4, 2).has_value());
    book.tick();
    EXPECT_NE(book.invite_for(id("bob-1")), nullptr);
    book.tick();
    EXPECT_EQ(book.invite_for(id("bob-1")), nullptr) << "expired";
    EXPECT_EQ(refusal(book.accept(id("bob-1"), 4)), "you have no invitation");
    ASSERT_TRUE(book.invite(id("ada-1"), id("bob-1"), 4, 100).has_value());
    const std::vector<CharacterId> playing = {id("bob-1")};
    book.keep_only(playing);
    EXPECT_EQ(book.invite_for(id("bob-1")), nullptr) << "the inviter stopped playing";
}

TEST(PartyBookRules, ACharacterThatStopsPlayingLeavesItsParty) {
    PartyBook book;
    ASSERT_TRUE(book.invite(id("ada-1"), id("bob-1"), 4, 100).has_value());
    ASSERT_TRUE(book.accept(id("bob-1"), 4).has_value());
    const std::vector<CharacterId> playing = {id("bob-1")};
    book.keep_only(playing);
    EXPECT_EQ(book.party_of(id("bob-1")), nullptr) << "a party of one ends";
}

// ---- The module on a server ----

struct Mark {
    std::string name;
    gameplay_api::Vec3 feet{};
    std::uint32_t client = 0;
    bool zone_wide = false;
    [[nodiscard]] bool operator==(const Mark&) const = default;
};

class Game {
public:
    explicit Game(const PartyConfig& config = {}) {
        app.world().insert_resource(config);
        app.world().insert_resource(engine_api::SimulationRng::from_seed(1));
        engine_api::add_ui_grid_contract(app);
        install_party(app);
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value());
    }

    // A playing body of character `<name>-1` (account `<name>`) for player `player_id` at `x`.
    engine_api::Entity player(std::uint32_t player_id, const std::string& name, float x) {
        engine_api::World& world = app.world();
        std::string lower = name;
        lower[0] = static_cast<char>(lower[0] - 'A' + 'a');
        const engine_api::Entity body = world.spawn();
        EXPECT_TRUE(world.set_name(body, "character_" + lower + "-1_1").has_value());
        world.add<PlayerId>(body, PlayerId{.value = player_id});
        world.add<gameplay_api::PlayingCharacter>(
            body, gameplay_api::PlayingCharacter{.id = id(lower + "-1"), .name = name, .account = {.value = lower}});
        world.add<engine_api::Transform>(body, engine_api::Transform{.translation = gameplay_api::Vec3{x, 0.9F, 0.0F}});
        return body;
    }

    void tick() {
        app.run_fixed_tick();
        for (const engine_api::Entity entity : app.world().holders_of<engine_api::RemoveNetEntity>()) {
            app.world().despawn(entity);
        }
    }

    // Runs `line` as sent by `player_id` (a request a client's button or field sends), then a tick.
    void send(std::uint32_t player_id, const std::string& line) {
        app.world().resource<engine_api::NetCommandSender>().client_id = player_id;
        const auto result = engine_api::run_command_line(app.world(), line);
        EXPECT_TRUE(result.has_value()) << line << ": " << (result ? "" : result.error().message);
        app.world().resource<engine_api::NetCommandSender>().client_id = std::nullopt;
        tick();
    }

    [[nodiscard]] PartyView view(const std::string& character) {
        const auto entity = gameplay_api::named_entity(app.world(), party_view_name(id(character)));
        if (!entity) {
            ADD_FAILURE() << "no party view of " << character;
            return {};
        }
        return app.world().get<PartyView>(*entity);
    }

    [[nodiscard]] std::optional<std::uint32_t> party_of(engine_api::Entity body) {
        if (!app.world().has<PartyMember>(body)) {
            return std::nullopt;
        }
        return app.world().get<PartyMember>(body).party;
    }

    // Every live party mark, by name.
    [[nodiscard]] std::vector<Mark> marks() {
        engine_api::World& world = app.world();
        std::vector<Mark> found;
        for (const engine_api::Entity entity : world.holders_of<gameplay_api::MapMarker>()) {
            if (world.has<engine_api::RemoveNetEntity>(entity) || world.has<engine_api::RetiredEntity>(entity) ||
                world.get<gameplay_api::MapMarker>(entity).kind != gameplay_api::MarkerKind::PartyMember) {
                continue;
            }
            found.push_back(Mark{.name = std::string(world.name_of(entity).value_or("")),
                                 .feet = world.get<engine_api::NetPose>(entity).translation,
                                 .client = world.get<engine_api::NetPrivateTo>(entity).client_id,
                                 .zone_wide = world.has<engine_api::NetZoneWide>(entity)});
        }
        std::ranges::sort(found, {}, &Mark::name);
        return found;
    }

    engine_api::App app;
};

using Names = std::vector<std::string>;

TEST(PartyModule, MembersShareAPartySeeEachOtherPrivatelyAndLeaveTogether) {
    Game game;
    const auto ada = game.player(0, "Ada", 0.0F);
    const auto bob = game.player(1, "Bob", 20.0F);
    game.tick();
    game.send(0, "party.invite bob");
    EXPECT_EQ(game.view("bob-1").invited_by, "Ada");
    EXPECT_FALSE(game.party_of(ada).has_value()) << "no party before an answer";
    game.send(1, "party.accept");
    ASSERT_TRUE(game.party_of(ada).has_value());
    EXPECT_EQ(game.party_of(bob), game.party_of(ada));
    EXPECT_EQ(game.view("ada-1").members, (Names{"Ada", "Bob"}));
    EXPECT_EQ(game.view("bob-1").members, (Names{"Ada", "Bob"}));
    EXPECT_EQ(game.view("bob-1").invited_by, "");
    // Each sees the other's mark, at the other's feet, sent only to itself, whatever the distance.
    const float y = 0.9F - gameplay_api::CharacterSize{}.height / 2.0F;
    const std::vector<Mark> expected = {
        {.name = "party_mark_ada-1_bob-1", .feet = {20.0F, y, 0.0F}, .client = 0, .zone_wide = true},
        {.name = "party_mark_bob-1_ada-1", .feet = {0.0F, y, 0.0F}, .client = 1, .zone_wide = true}};
    EXPECT_EQ(game.marks(), expected);
    // The mark follows the member.
    game.app.world().get<engine_api::Transform>(bob).translation = gameplay_api::Vec3{30.0F, 0.9F, 5.0F};
    game.tick();
    ASSERT_EQ(game.marks().size(), 2U);
    EXPECT_EQ(game.marks()[0].feet, (gameplay_api::Vec3{30.0F, y, 5.0F}));
    game.send(1, "party.leave");
    EXPECT_FALSE(game.party_of(ada).has_value());
    EXPECT_FALSE(game.party_of(bob).has_value());
    EXPECT_TRUE(game.marks().empty());
    EXPECT_TRUE(game.view("ada-1").members.empty());
}

TEST(PartyModule, ARefusedRequestIsThePlayersNoticeNotAnError) {
    Game game;
    game.player(0, "Ada", 0.0F);
    game.player(1, "Bob", 1.0F);
    game.tick();
    game.send(0, "party.invite nobodyhere");
    EXPECT_EQ(game.view("ada-1").notice, "nobody called nobodyhere is playing");
    game.send(1, "party.accept");
    EXPECT_EQ(game.view("bob-1").notice, "you have no invitation");
    const std::uint32_t serial = game.view("ada-1").notice_serial;
    game.send(0, "party.invite nobodyhere");
    EXPECT_EQ(game.view("ada-1").notice_serial, serial + 1) << "the same refusal again is a new notice";
    game.send(0, "party.invite Bob");
    EXPECT_EQ(game.view("ada-1").notice, "") << "a request that worked clears it";
}

TEST(PartyModule, TheLeaderKicksAndALogoutLeavesTheParty) {
    Game game;
    game.player(0, "Ada", 0.0F);
    const auto bob = game.player(1, "Bob", 1.0F);
    const auto cid = game.player(2, "Cid", 2.0F);
    game.tick();
    game.send(0, "party.invite Bob");
    game.send(1, "party.accept");
    game.send(0, "party.invite Cid");
    game.send(2, "party.accept");
    EXPECT_EQ(game.view("cid-1").members, (Names{"Ada", "Bob", "Cid"}));
    EXPECT_EQ(game.marks().size(), 6U) << "every member sees the two others";
    game.send(1, "party.kick Cid");
    EXPECT_EQ(game.view("bob-1").notice, "only the party's leader removes members");
    game.send(0, "party.kick Cid");
    EXPECT_FALSE(game.party_of(cid).has_value());
    // Bob logs out: his body goes, he leaves, and a party of one ends.
    game.app.world().despawn(bob);
    game.tick();
    EXPECT_TRUE(game.view("ada-1").members.empty());
    EXPECT_TRUE(game.marks().empty());
}

TEST(PartyModule, AFullPartyRefusesAndAnInvitationExpires) {
    Game game(PartyConfig{.max_members = 2, .invite_seconds = 0.25F, .notice_seconds = 5.0F});
    game.player(0, "Ada", 0.0F);
    game.player(1, "Bob", 1.0F);
    game.player(2, "Cid", 2.0F);
    game.tick();
    game.send(0, "party.invite Cid");
    for (int i = 0; i < 20; ++i) {
        game.tick();
    }
    EXPECT_EQ(game.view("cid-1").invited_by, "") << "expired after 0.25 s";
    game.send(0, "party.invite Bob");
    game.send(1, "party.accept");
    game.send(0, "party.invite Cid");
    EXPECT_EQ(game.view("ada-1").notice, "the party is full (2)");
}

TEST(PartyModule, TheHudLineNamesTheLeaderAndAnInvitation) {
    EXPECT_EQ(
        party_line(PartyView{.character = id("bob-1"), .members = {"Ada", "Bob"}, .invited_by = {}, .notice = {}}),
        "Party: Ada (leader), Bob");
    EXPECT_EQ(party_line(PartyView{.character = id("cid-1"), .members = {}, .invited_by = "Ada", .notice = {}}),
              "Ada invites you to a party");
}

// ---- new in C++ ----

TEST(PartyModule, AClientActsOnlyForItsOwnCharacter) {
    Game game;
    const auto ada = game.player(0, "Ada", 0.0F);
    game.player(1, "Bob", 1.0F);
    game.player(2, "Cid", 2.0F);
    game.tick();
    game.send(0, "party.invite Bob");
    // Cid was not invited: accepting is refused, and nobody can accept for Bob.
    game.send(2, "party.accept");
    EXPECT_EQ(game.view("cid-1").notice, "you have no invitation");
    EXPECT_FALSE(game.party_of(ada).has_value());
    // A connection that plays nothing changes nothing.
    game.send(9, "party.invite Cid");
    EXPECT_EQ(game.view("cid-1").invited_by, "");
}

TEST(PartyModule, AnOverlongNameIsCutAndAReturningCharacterGetsAFreshView) {
    Game game;
    game.player(0, "Ada", 0.0F);
    const auto bob = game.player(1, "Bob", 1.0F);
    game.tick();
    game.send(0, "party.invite " + std::string(600, 'x'));
    EXPECT_LT(game.view("ada-1").notice.size(), 200U);
    game.app.world().despawn(bob);
    game.tick();
    game.player(1, "Bob", 1.0F);
    game.tick();
    EXPECT_TRUE(game.view("bob-1").members.empty());
}

}  // namespace
}  // namespace retreat::modules_party
