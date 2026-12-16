// Hidden doors with only the contract: the channel opens the wall (and makes its piece pass-through), interruptions
// cancel it, reach, the shared F, the reset, the roll and the look.
//
// Replaces the Rust tests (tests/hidden_doors/main.rs):
// - the_door_entity_appears_with_the_piece_and_is_sent_to_the_whole_dungeon
// - a_completed_channel_opens_the_door_and_makes_its_piece_pass_through
// - moving_a_hit_an_attack_or_pressing_again_cancels_with_a_notice
// - a_door_opened_by_someone_else_meanwhile_cancels_the_channel
// - out_of_reach_or_with_no_door_near_f_does_nothing_and_says_nothing
// - another_modules_channel_is_left_alone
// - a_reset_of_the_doors_dungeon_closes_it_again
// - close_now_and_the_commands_name_the_known_doors
// - a_client_sends_door_use_to_the_server_and_does_nothing_itself
// - the_look_rolls_aside_while_the_piece_is_hidden_and_comes_back_when_closed
// - the_roll_pose_eases_along_the_direction_and_turns_like_a_wheel
// - reach_is_measured_from_the_pieces_footprint_and_height
// - a_vertical_roll_direction_is_refused_at_startup
// - a_door_listed_twice_is_refused_at_startup
// Added: a piece that is no cuboid is reported once and gets no door; the door appears when its piece does.
#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <functional>

#include "harness.hpp"
#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/intangible.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/gate.hpp"
#include "retreat_gameplay_api/messages.hpp"

namespace retreat::modules_hidden_doors {
namespace {

using namespace testing;
using gameplay_api::Channel;
using gameplay_api::ChannelAction;

TEST(HiddenDoors, TheDoorEntityAppearsWithThePieceAndIsSentToTheWholeDungeon) {
    DoorApp game;
    const auto found = game.app.world().find_by_name("hidden_door_secret_wall");
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(door_entity_name("secret_wall"), "hidden_door_secret_wall");
    EXPECT_FALSE(game.door_state().open);
    EXPECT_TRUE(game.app.world().has<api::NetZoneWide>(*found));
    EXPECT_EQ(game.app.world().get<api::NetPose>(*found).translation, wall_at);
    game.ok("assert.door secret_wall closed");
    EXPECT_FALSE(game.is_intangible());
}

TEST(HiddenDoors, ACompletedChannelOpensTheDoorAndMakesItsPiecePassThrough) {
    DoorApp game;
    const auto ada = game.character(near_wall);
    game.ok("door.use");
    const auto channel = game.channel(ada);
    if (!channel.has_value()) {
        FAIL() << "no channel runs";
    }
    EXPECT_EQ(channel->action, ChannelAction::OpenDoor);
    EXPECT_EQ(gameplay_api::channel_action_label(channel->action), "Opening the wall");
    game.ticks(second - 1);
    EXPECT_FALSE(game.door_state().open) << "not before the channel ends";
    EXPECT_FALSE(game.is_intangible());
    game.tick();
    EXPECT_FALSE(game.channel(ada).has_value());
    const auto state = game.door_state();
    EXPECT_TRUE(state.open);
    EXPECT_EQ(state.opened, 1U);
    EXPECT_TRUE(game.is_intangible()) << "the passage is free in the same tick";
    game.ok("assert.door secret_wall open");
    EXPECT_NE(game.run("assert.door_rolled secret_wall 1"), "");
    // The opening is heard once at the wall (the first sight of the door was silent); the roll counts up meanwhile.
    auto& events = game.app.world().resource<api::SoundEvents>();
    std::vector<std::pair<std::string, Vec3>> heard;
    game.ticks(second);
    game.ok("assert.door_rolled secret_wall 1");
    heard.reserve(events.requests.size());
    for (const auto& event : events.requests) {
        heard.emplace_back(event.id, event.at ? event.at->position : Vec3{});
    }
    ASSERT_EQ(heard.size(), 1U);
    EXPECT_EQ(heard[0].first, "hidden_door/secret_wall/1");
    EXPECT_EQ(heard[0].second, wall_at);
}

struct Interruption {
    const char* text;
    std::function<void(DoorApp&, api::Entity)> interrupt;
};

TEST(HiddenDoors, MovingAHitAnAttackOrPressingAgainCancelsWithANotice) {
    const std::array<Interruption, 4> cases{{
        {.text = "Cancelled: you moved",
         .interrupt = [](DoorApp& game,
                         api::Entity body) { game.app.world().get<api::Transform>(body).translation.x -= 1.0F; }},
        {.text = "Cancelled: you were hit",
         .interrupt =
             [](DoorApp& game, api::Entity body) {
                 gameplay_api::write_message(game.app.world(),
                                             gameplay_api::HitApplied{.target = body,
                                                                      .attacker = std::nullopt,
                                                                      .amount = 3,
                                                                      .kind = gameplay_api::HitKind::Melee,
                                                                      .blocked = false,
                                                                      .remaining = 7});
             }},
        {.text = "Cancelled: you attacked",
         .interrupt =
             [](DoorApp& game, api::Entity body) {
                 gameplay_api::write_message(game.app.world(), gameplay_api::AttackStarted{.attacker = body});
             }},
        {.text = "Cancelled", .interrupt = [](DoorApp& game, api::Entity) { game.ok("door.use"); }},
    }};
    for (const auto& item : cases) {
        DoorApp game;
        const auto ada = game.character(near_wall);
        game.ok("door.use");
        game.ticks(10);
        item.interrupt(game, ada);
        game.tick();
        EXPECT_FALSE(game.channel(ada).has_value()) << item.text;
        EXPECT_EQ(game.notice(ada), item.text);
        game.ticks(second);
        EXPECT_FALSE(game.door_state().open) << item.text << ": no effect";
        EXPECT_FALSE(game.is_intangible());
    }
}

TEST(HiddenDoors, ADoorOpenedBySomeoneElseMeanwhileCancelsTheChannel) {
    DoorApp game;
    const auto ada = game.character(near_wall);
    game.ok("door.use");
    game.tick();
    game.ok("door.open_now secret_wall");
    game.tick();
    EXPECT_FALSE(game.channel(ada).has_value());
    EXPECT_EQ(game.notice(ada), "Cancelled: it is open");
    EXPECT_EQ(game.door_state().opened, 1U) << "opened once";
}

TEST(HiddenDoors, OutOfReachOrWithNoDoorNearFDoesNothingAndSaysNothing) {
    // Too far beside the wall, on a floor above it, and with no doors at all.
    struct Case {
        HiddenDoorsConfig made;
        Vec3 feet;
    };
    const std::array<Case, 3> cases{{{.made = config(), .feet = Vec3{7.0F, 0.0F, 0.0F}},
                                     {.made = config(), .feet = Vec3{9.0F, 3.5F, 0.0F}},
                                     {.made = HiddenDoorsConfig{}, .feet = near_wall}}};
    for (const auto& item : cases) {
        DoorApp game(item.made);
        const auto ada = game.character(item.feet);
        game.ok("door.use");  // silent: F is shared with other modules
        game.ticks(second + 2);
        EXPECT_FALSE(game.channel(ada).has_value());
        EXPECT_FALSE(game.notice(ada).has_value());
    }
}

TEST(HiddenDoors, AnotherModulesChannelIsLeftAlone) {
    DoorApp game;
    const auto ada = game.character(near_wall);
    game.app.world().add<Channel>(ada, Channel::start(ChannelAction::OpenLoot, 100, near_wall));
    game.ok("door.use");
    const auto channel = game.channel(ada);
    if (!channel.has_value()) {
        FAIL() << "no channel runs";
    }
    EXPECT_EQ(channel->action, ChannelAction::OpenLoot);
    EXPECT_FALSE(game.notice(ada).has_value());
}

TEST(HiddenDoors, AResetOfTheDoorsDungeonClosesItAgain) {
    DoorApp game;
    game.ok("door.open_now secret_wall");
    game.ticks(2);
    EXPECT_TRUE(game.is_intangible());
    gameplay_api::write_message(game.app.world(), gameplay_api::DungeonReset{.area = {"city"}});
    game.tick();
    EXPECT_TRUE(game.door_state().open) << "another area's reset";
    gameplay_api::write_message(game.app.world(), gameplay_api::DungeonReset{.area = {"dungeon"}});
    game.tick();
    const auto state = game.door_state();
    EXPECT_FALSE(state.open);
    EXPECT_EQ(state.roll_ticks, 0U);
    EXPECT_FALSE(game.is_intangible()) << "solid again";
    game.ok("assert.door secret_wall closed");
    // It can be opened again, and that is a new opening.
    game.ok("door.open_now secret_wall");
    EXPECT_EQ(game.door_state().opened, 2U);
}

TEST(HiddenDoors, CloseNowAndTheCommandsNameTheKnownDoors) {
    DoorApp game;
    game.ok("door.open_now secret_wall");
    game.tick();
    game.ok("door.close_now secret_wall");
    game.tick();
    EXPECT_FALSE(game.is_intangible());
    EXPECT_NE(game.run("door.open_now nowhere").find("secret_wall"), std::string::npos);
    EXPECT_NE(game.run("assert.door secret_wall ajar").find("open"), std::string::npos);
}

TEST(HiddenDoors, AClientSendsDoorUseToTheServerAndDoesNothingItself) {
    DoorApp game;
    const auto ada = game.character(near_wall);
    game.app.world().resource<api::NetInputQueue>().accepting = true;
    game.ok("door.use");
    EXPECT_FALSE(game.channel(ada).has_value());
    EXPECT_EQ(game.app.world().resource<api::NetInputQueue>().lines, std::vector<std::string>{"door.use"});
}

TEST(HiddenDoors, TheLookRollsAsideWhileThePieceIsHiddenAndComesBackWhenClosed) {
    DoorApp game;
    game.app.run_schedule(api::Schedule::Update);
    const auto look_found = game.app.world().find_by_name(door_look_name("secret_wall"));
    ASSERT_TRUE(look_found.has_value());
    const auto look = *look_found;
    EXPECT_EQ(door_look_name("secret_wall"), "hidden_door_secret_wall/look");
    const auto piece = game.piece();
    EXPECT_TRUE(game.app.world().has<api::HideVisuals>(look)) << "closed";
    EXPECT_FALSE(game.app.world().has<api::HideVisuals>(piece));
    const auto& visual = game.app.world().get<api::BoxVisual>(look);
    EXPECT_EQ(visual.size, wall_half * 2.0F);
    game.ok("door.open_now secret_wall");
    game.ticks(second + 1);
    game.app.run_schedule(api::Schedule::Update);
    EXPECT_FALSE(game.app.world().has<api::HideVisuals>(look)) << "open";
    EXPECT_TRUE(game.app.world().has<api::HideVisuals>(piece));
    const Vec3 at = game.app.world().get<api::Transform>(look).translation;
    const Vec3 away = at - (wall_at + Vec3{0.0F, 0.0F, 4.0F});
    EXPECT_LT(coresdk_math::length(away), 1.0e-4F) << "rolled 4 m along +Z";
    game.ok("door.close_now secret_wall");
    game.tick();
    game.app.run_schedule(api::Schedule::Update);
    EXPECT_TRUE(game.app.world().has<api::HideVisuals>(look));
    EXPECT_FALSE(game.app.world().has<api::HideVisuals>(piece));
}

TEST(HiddenDoors, TheRollPoseEasesAlongTheDirectionAndTurnsLikeAWheel) {
    const Vec3 x_axis{1.0F, 0.0F, 0.0F};
    const auto start = roll_pose(0.0F, x_axis, 4.0F, 2.0F);
    EXPECT_EQ(start.offset, (Vec3{0.0F, 0.0F, 0.0F}));
    EXPECT_EQ(start.angle, 0.0F);
    const auto half = roll_pose(0.5F, x_axis, 4.0F, 2.0F);
    EXPECT_LT(coresdk_math::length(half.offset - x_axis * 2.0F), 1.0e-5F) << "smoothstep(0.5) = 0.5";
    EXPECT_NEAR(half.angle, 1.0F, 1.0e-5F);
    const auto early = roll_pose(0.1F, x_axis, 4.0F, 2.0F);
    EXPECT_LT(early.offset.x, 0.4F) << "eased: slow at the start";
    const auto end = roll_pose(1.5F, x_axis, 4.0F, 2.0F);
    EXPECT_LT(coresdk_math::length(end.offset - x_axis * 4.0F), 1.0e-5F) << "clamped";
    EXPECT_NEAR(end.angle, 2.0F, 1.0e-5F) << "distance / radius";
    // Rolling forward: the top of the wheel moves ahead along the direction.
    const Vec3 top = coresdk_math::rotate(end.rotation(), Vec3{0.0F, 1.0F, 0.0F});
    EXPECT_GT(top.x, 0.5F);
    EXPECT_LT(std::abs(end.axis.y), 1.0e-6F) << "a horizontal axis";
    EXPECT_EQ(roll_pose(1.0F, Vec3{0.0F, 0.0F, 1.0F}, 4.0F, 0.0F).angle, 0.0F) << "no radius: no turn";
}

TEST(HiddenDoors, ReachIsMeasuredFromThePiecesFootprintAndHeight) {
    const api::Transform wall{.translation = wall_at};
    const auto distance = [&](Vec3 feet) { return distance_to_piece(wall, wall_half, feet, 1.5F); };
    EXPECT_EQ(distance({9.0F, 0.0F, 0.0F}), std::optional<float>(0.5F));
    EXPECT_EQ(distance({10.0F, 0.0F, 0.0F}), std::optional<float>(0.0F)) << "inside";
    const auto corner = distance({8.5F, 0.0F, 3.0F});
    ASSERT_TRUE(corner.has_value());
    EXPECT_NEAR(*corner, std::sqrt(2.0F), 1.0e-5F);
    EXPECT_FALSE(distance({9.0F, 3.5F, 0.0F}).has_value()) << "above its top";
    EXPECT_FALSE(distance({9.0F, -2.0F, 0.0F}).has_value()) << "far below";
}

TEST(HiddenDoors, AVerticalRollDirectionIsRefusedAtStartup) {
    auto made = config();
    made.doors[0].roll_direction = {0.0F, 1.0F, 0.0F};
    try {
        const DoorApp game(made);
        FAIL() << "the install must throw";
    } catch (const api::FatalError& error) {
        EXPECT_NE(std::string(error.what()).find("roll_direction"), std::string::npos) << error.what();
    }
}

TEST(HiddenDoors, ADoorListedTwiceIsRefusedAtStartup) {
    auto made = config();
    made.doors = {secret_wall(), secret_wall()};
    try {
        const DoorApp game(made);
        FAIL() << "the install must throw";
    } catch (const api::FatalError& error) {
        EXPECT_NE(std::string(error.what()).find("listed twice"), std::string::npos) << error.what();
    }
}

TEST(HiddenDoors, TheDoorAppearsWhenItsPieceDoesAndAPieceThatIsNoCuboidGetsNone) {
    DoorApp game(config(), false);
    EXPECT_FALSE(game.app.world().find_by_name("hidden_door_secret_wall").has_value()) << "no piece yet";
    const auto piece = game.add_piece("secret_wall");
    game.app.world().add<api::PhysicsBody>(
        piece, api::PhysicsBody{.kind = api::PhysicsBodyKind::Fixed, .shape = api::PhysicsShape::ball(1.0F)});
    game.ticks(3);
    EXPECT_FALSE(game.app.world().find_by_name("hidden_door_secret_wall").has_value()) << "a ball is no door";
    game.app.world().add<api::PhysicsBody>(
        piece, api::PhysicsBody{.kind = api::PhysicsBodyKind::Fixed, .shape = api::PhysicsShape::cuboid(wall_half)});
    game.tick();
    EXPECT_TRUE(game.app.world().find_by_name("hidden_door_secret_wall").has_value());
}

}  // namespace
}  // namespace retreat::modules_hidden_doors
