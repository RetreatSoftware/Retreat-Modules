// Replaces tests/character_visuals/layered.rs (speed_and_direction_pick_the_gait_and_its_rate,
// a_new_gait_fades_in_over_the_crossfade_in_phase,
// an_attack_plays_on_the_upper_body_at_the_weapons_rate_over_locomotion,
// a_combo_step_plays_its_own_clip_fast_to_the_hit_then_slowly_through_the_recovery,
// a_clip_split_moves_on_exactly_across_the_hit, bare_hands_raise_their_fists_only_after_a_punch_or_a_hit,
// a_hit_cuts_an_attack_short_and_flinches, dodges_jumps_and_death_take_the_whole_body,
// the_guard_raises_then_holds_and_casts_and_buffs_play_on_the_upper_body,
// a_frozen_animator_keeps_its_pose_and_a_posed_one_shows_one_clip, a_layered_config_names_only_clips_it_has,
// a_layered_player_faces_its_look_plays_from_the_clip_file_and_is_not_hidden_dead, a_player_wears_its_shown_equipment,
// item_looks_need_a_layered_model_and_each_base_once, a_hit_cancels_a_dodge_and_nothing_starts_over_the_flinch) and
// the two unit tests of src/layered.rs (directions_share_between_neighbours, velocity_is_measured_against_the_facing).
#include "retreat_module_character_visuals/layered.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "harness.hpp"
#include "retreat_engine_api/character_visual.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/shown_equipment.hpp"

namespace retreat::modules_character_visuals {
namespace {

using coresdk_math::Vec2;
using gameplay_api::AbilityLook;
using gameplay_api::WeaponStyle;
using Names = std::vector<std::string>;

constexpr float pi = std::numbers::pi_v<float>;
constexpr float frame_seconds = 1.0F / 64.0F;
constexpr auto base = AnimationLayer::Base;
constexpr auto arms = AnimationLayer::Arms;
constexpr auto upper = AnimationLayer::Upper;

ClipInfo info(const std::string& name, float duration, bool looping = false, float speed = 0.0F) {
    return {.name = name, .duration = duration, .looping = looping, .speed = speed};
}

DirectionalGait gait(const std::string& prefix, float speed) {
    return {.forward = prefix,
            .back = prefix + "_back",
            .left = prefix + "_strafe_left",
            .right = prefix + "_strafe_right",
            .speed = speed};
}

// The crawler's clip names with round numbers.
LayeredAnimations animations() {
    std::vector<ClipInfo> clips{info("idle", 3.0F, true), info("walk", 1.0F, true, 1.5F),
                                info("sprint", 0.6F, true, 9.0F)};
    for (const auto& [prefix, duration, speed] :
         {std::tuple{std::string("jog"), 0.8F, 3.0F}, std::tuple{std::string("run"), 0.6F, 6.0F}}) {
        for (const char* suffix : {"", "_back", "_strafe_left", "_strafe_right"}) {
            clips.push_back(info(prefix + suffix, duration, true, speed));
        }
    }
    for (const char* stance :
         {"unarmed_idle", "sword_shield_idle", "greatsword_idle", "bow_idle", "staff_idle", "block_hold", "jump_air"}) {
        clips.push_back(info(stance, 2.0F, true));
    }
    for (const auto& [name, duration] : std::initializer_list<std::pair<const char*, float>>{{"unarmed_punch", 0.6F},
                                                                                             {"sword_slash", 0.5F},
                                                                                             {"greatsword_slash", 1.0F},
                                                                                             {"bow_shot", 0.7F},
                                                                                             {"staff_bolt", 0.8F},
                                                                                             {"block_raise", 0.2F},
                                                                                             {"jump_start", 0.2F},
                                                                                             {"jump_land", 0.4F},
                                                                                             {"dodge_forward", 0.5F},
                                                                                             {"dodge_back", 0.5F},
                                                                                             {"dodge_left", 0.5F},
                                                                                             {"dodge_right", 0.5F},
                                                                                             {"hit_flinch", 0.3F},
                                                                                             {"death", 1.4F},
                                                                                             {"cast", 0.8F},
                                                                                             {"buff", 1.0F}}) {
        clips.push_back(info(name, duration));
    }
    // The sword's second combo step: 0.5 s, its hit at 0.15 s.
    clips.push_back({.name = "sword_combo_2", .duration = 0.5F, .hit_time = 0.15F});
    return {.clips_file = "models/anims.glb",
            .clips = clips,
            .masks = {{.name = "arms", .joints = {"upper_arm_l"}},
                      {.name = "upper", .joints = {"spine_01", "upper_arm_l"}}},
            .arms_mask = "arms",
            .upper_mask = "upper",
            .idle = "idle",
            .walk = "walk",
            .walk_speed = 1.5F,
            .jog = gait("jog", 3.0F),
            .run = gait("run", 6.0F),
            .sprint = "sprint",
            .sprint_speed = 9.0F,
            .walk_from = 0.5F,
            .jog_from = 2.2F,
            .run_from = 4.5F,
            .sprint_from = 7.5F,
            .bare_hands = {.stance = "unarmed_idle", .attacks = {"unarmed_punch"}},
            .one_handed = {.stance = "sword_shield_idle", .attacks = {"sword_slash", "sword_combo_2"}},
            .two_handed = {.stance = "greatsword_idle", .attacks = {"greatsword_slash"}},
            .bow = {.stance = "bow_idle", .attacks = {"bow_shot"}},
            .staff = {.stance = "staff_idle", .attacks = {"staff_bolt"}},
            .block_raise = "block_raise",
            .block_hold = "block_hold",
            .jump_start = "jump_start",
            .jump_air = "jump_air",
            .jump_land = "jump_land",
            .dodge = {.forward = "dodge_forward", .back = "dodge_back", .left = "dodge_left", .right = "dodge_right"},
            .hit = "hit_flinch",
            .death = "death",
            .cast = "cast",
            .buff = "buff",
            .crossfade_seconds = 0.15F,
            .bare_hands_guard_seconds = 4.0F};
}

LayeredModel body() {
    return {.path = "models/body.glb", .scale = 1.0F, .yaw = pi, .animations = animations()};
}

// Facing -Z (yaw 0): forward is -Z, right is +X.
AnimatorInput moving(float x, float z) {
    AnimatorInput input;
    input.velocity = {x, 0.0F, z};
    input.grounded = true;
    input.health = 100;
    return input;
}

void run_frames(Animator& animator, const AnimatorInput& input, int frames) {
    const LayeredAnimations all = animations();
    for (int frame = 0; frame < frames; ++frame) {
        animator.step(all, input, frame_seconds);
    }
}

Names clips_on(const Animator& animator, AnimationLayer layer) {
    Names listed;
    for (const LayerClip* entry : animator.playing(layer)) {
        listed.push_back(entry->clip);
    }
    return listed;
}

bool shows(const Animator& animator, AnimationLayer layer, const std::string& clip) {
    const Names listed = clips_on(animator, layer);
    return std::ranges::find(listed, clip) != listed.end();
}

// The one clip at full weight.
std::string only(const Animator& animator, AnimationLayer layer) {
    Names full;
    for (const LayerClip* entry : animator.playing(layer)) {
        if (entry->weight >= 0.999F) {
            full.push_back(entry->clip);
        }
    }
    EXPECT_EQ(full.size(), 1U) << layer_name(layer);
    return full.empty() ? std::string() : full.front();
}

const LayerClip& entry_of(const Animator& animator, const std::string& clip) {
    for (const LayerClip* entry : animator.playing(base)) {
        if (entry->clip == clip) {
            return *entry;
        }
    }
    ADD_FAILURE() << "no " << clip << " on the base";
    static const LayerClip none;
    return none;
}

std::string action_clip(const std::optional<Action>& action) {
    return action ? action->clip : std::string();
}

// The action, or a blank one (which then fails the expectation on it).
Action running(const std::optional<Action>& action) {
    return action.value_or(Action{});
}

Names gait_clips(float speed, Vec2 relative, float* rate = nullptr) {
    const auto choice = gait_for(animations(), speed, relative);
    Names listed;
    if (choice) {
        for (const auto& [clip, weight] : choice->clips) {
            listed.push_back(clip);
        }
        if (rate != nullptr) {
            *rate = choice->rate;
        }
    }
    return listed;
}

TEST(Layered, DirectionsShareBetweenNeighbours) {
    EXPECT_EQ(direction_weights({0.0F, 1.0F}), (std::array{1.0F, 0.0F, 0.0F, 0.0F}));
    EXPECT_NEAR(direction_weights({1.0F, 0.0F})[1], 1.0F, 1e-5F);
    EXPECT_NEAR(direction_weights({0.0F, -1.0F})[2], 1.0F, 1e-5F);
    EXPECT_NEAR(direction_weights({-1.0F, 0.0F})[3], 1.0F, 1e-5F);
    const auto diagonal = direction_weights({1.0F, 1.0F});
    EXPECT_NEAR(diagonal[0], 0.5F, 1e-5F);
    EXPECT_NEAR(diagonal[1], 0.5F, 1e-5F);
    // Straight ahead with a rounding error to the left (atan2 of -0: 360 degrees).
    const auto ahead = direction_weights({-6.6e-8F, 1.5F});
    EXPECT_NEAR(ahead[0], 1.0F, 1e-5F);
    for (const float weight : ahead) {
        EXPECT_TRUE(weight >= 0.0F && weight <= 1.0F) << weight;
    }
    const auto back_left = direction_weights({-1.0F, -1.0F});
    EXPECT_NEAR(back_left[2], 0.5F, 1e-5F);
    EXPECT_NEAR(back_left[3], 0.5F, 1e-5F);
}

TEST(Layered, VelocityIsMeasuredAgainstTheFacing) {
    // Facing -Z (yaw 0): moving along -Z is forward, +X is right.
    const Vec2 forward = relative_ground_velocity({0.0F, 0.0F, -3.0F}, 0.0F);
    EXPECT_NEAR(forward.x, 0.0F, 1e-5F);
    EXPECT_NEAR(forward.y, 3.0F, 1e-5F);
    const Vec2 right = relative_ground_velocity({2.0F, 5.0F, 0.0F}, 0.0F);
    EXPECT_NEAR(right.x, 2.0F, 1e-5F);
    EXPECT_NEAR(right.y, 0.0F, 1e-5F);
    // Facing -X (yaw +90 degrees): moving along +Z is to the left.
    const Vec2 left = relative_ground_velocity({0.0F, 0.0F, 1.0F}, pi / 2.0F);
    EXPECT_NEAR(left.x, -1.0F, 1e-5F);
    EXPECT_NEAR(left.y, 0.0F, 1e-5F);
}

TEST(Layered, SpeedAndDirectionPickTheGaitAndItsRate) {
    const Vec2 forward{0.0F, 1.0F};
    const Vec2 backward{0.0F, -1.0F};
    float rate = 0.0F;
    EXPECT_FALSE(gait_for(animations(), 0.3F, forward).has_value());
    EXPECT_EQ(gait_clips(1.5F, forward, &rate), Names{"walk"});
    EXPECT_NEAR(rate, 1.0F, 1e-6F);
    EXPECT_EQ(gait_clips(2.4F, forward, &rate), Names{"jog"});
    EXPECT_NEAR(rate, 0.8F, 1e-6F) << "rate = speed / authored speed";
    EXPECT_EQ(gait_clips(6.0F, {-1.0F, 0.0F}), Names{"run_strafe_left"});
    EXPECT_EQ(gait_clips(6.0F, backward), Names{"run_back"});
    EXPECT_EQ(gait_clips(9.0F, forward), Names{"sprint"});
    // Walking or sprinting another way uses the jog and run directions.
    EXPECT_EQ(gait_clips(1.5F, backward, &rate), Names{"jog_back"});
    EXPECT_NEAR(rate, 0.5F, 1e-6F);
    EXPECT_EQ(gait_clips(9.0F, {1.0F, 0.0F}), Names{"run_strafe_right"});
    // A diagonal blends its two directions.
    EXPECT_EQ(gait_clips(6.0F, {1.0F, 1.0F}).size(), 2U);
}

TEST(Layered, ANewGaitFadesInOverTheCrossfadeInPhase) {
    Animator animator;
    run_frames(animator, moving(0.0F, -6.0F), 64);
    EXPECT_EQ(only(animator, base), "run");
    // Slowing to a jog: after 4 frames (of a 0.15 s crossfade) both show.
    run_frames(animator, moving(0.0F, -3.0F), 4);
    EXPECT_EQ(clips_on(animator, base).size(), 2U);
    const float jog = entry_of(animator, "jog").weight;
    EXPECT_TRUE(jog > 0.2F && jog < 0.6F) << jog;
    // In phase: both clips at the same fraction of their cycle.
    EXPECT_NEAR(entry_of(animator, "run").time / 0.6F, entry_of(animator, "jog").time / 0.8F, 1e-4F);
    run_frames(animator, moving(0.0F, -3.0F), 16);
    EXPECT_EQ(only(animator, base), "jog");
    EXPECT_EQ(clips_on(animator, base).size(), 1U) << "run left";
}

TEST(Layered, AnAttackPlaysOnTheUpperBodyAtTheWeaponsRateOverLocomotion) {
    Animator animator;
    AnimatorInput input = moving(0.0F, -3.0F);
    input.shown.main_hand = WeaponStyle::TwoHanded;
    run_frames(animator, input, 32);
    EXPECT_EQ(only(animator, arms), "greatsword_idle");
    EXPECT_EQ(clips_on(animator, upper), Names{});
    // A war axe: 0.9 s, the greatsword slash is 1 s, so it plays at 1/0.9.
    input.shown.count_attack(WeaponStyle::TwoHanded, 0.9F);
    run_frames(animator, input, 16);
    EXPECT_EQ(only(animator, upper), "greatsword_slash");
    EXPECT_EQ(only(animator, base), "jog");
    ASSERT_TRUE(animator.upper_action.has_value());
    EXPECT_NEAR(running(animator.upper_action).rate, 1.0F / 0.9F, 1e-4F);
    // It starts at 0 in the frame the count rose, then runs 15 frames.
    EXPECT_NEAR(running(animator.upper_action).time, 15.0F * frame_seconds / 0.9F, 1e-4F);
    // It ends after its 0.9 s and fades out.
    run_frames(animator, input, 64);
    EXPECT_EQ(clips_on(animator, upper), Names{});
    // Every clip the engine gets is listed once, with its mask.
    const auto playback = animator.playback(animations());
    const auto stance = std::ranges::find(playback, "greatsword_idle", &engine_api::ClipPlayback::clip);
    ASSERT_NE(stance, playback.end());
    EXPECT_EQ(stance->mask, "arms");
    EXPECT_TRUE(stance->time.has_value());
}

TEST(Layered, AComboStepPlaysItsOwnClipFastToTheHitThenSlowlyThroughTheRecovery) {
    Animator animator;
    AnimatorInput input = moving(0.0F, 0.0F);
    input.shown.main_hand = WeaponStyle::OneHanded;
    run_frames(animator, input, 8);
    // Step 2 (index 1): wind-up 0.075 s, longest recovery 0.7 s.
    input.shown.count_combo_attack(WeaponStyle::OneHanded, 1, 0.075F, 0.7F);
    run_frames(animator, input, 1);
    EXPECT_EQ(action_clip(animator.upper_action), "sword_combo_2") << "each step has its own clip";
    EXPECT_NEAR(running(animator.upper_action).rate, 0.15F / 0.075F, 1e-4F) << "to the hit";
    // After the wind-up the clip is past its hit and runs at (0.5 - 0.15) / 0.7.
    run_frames(animator, input, 8);
    ASSERT_TRUE(animator.upper_action.has_value());
    EXPECT_NEAR(running(animator.upper_action).rate, 0.35F / 0.7F, 1e-4F) << "after";
    // It starts at 0 in the frame the count rose, then runs 8 frames.
    EXPECT_NEAR(running(animator.upper_action).time, 0.15F + (((8.0F * frame_seconds) - 0.075F) * 0.5F), 1e-4F);
    // The steps wrap around past the list: step 3 is the opening clip again.
    input.shown.count_combo_attack(WeaponStyle::OneHanded, 2, 0.075F, 0.7F);
    run_frames(animator, input, 1);
    EXPECT_EQ(action_clip(animator.upper_action), "sword_slash");
}

TEST(Layered, AClipSplitMovesOnExactlyAcrossTheHit) {
    ClipInfo clip = info("swing", 0.6F);
    clip.hit_time = 0.2F;
    Action action = running(combo_attack_action(clip, 0.1F, 0.8F));
    EXPECT_EQ(action.clip, "swing");
    action.advance(0.05F);
    EXPECT_NEAR(action.time, 0.1F, 1e-6F);
    action.advance(0.1F);
    // 0.05 s to the hit at rate 2, then 0.05 s at rate 0.5.
    EXPECT_NEAR(action.time, 0.225F, 1e-6F);
    EXPECT_FALSE(combo_attack_action(info("swing", 0.6F), 0.1F, 0.8F).has_value());
}

TEST(Layered, BareHandsRaiseTheirFistsOnlyAfterAPunchOrAHit) {
    Animator animator;
    AnimatorInput input = moving(0.0F, 0.0F);
    run_frames(animator, input, 8);
    EXPECT_EQ(only(animator, base), "idle");
    EXPECT_EQ(clips_on(animator, arms), Names{});
    input.shown.count_attack(std::nullopt, 0.6F);
    run_frames(animator, input, 16);
    EXPECT_EQ(only(animator, upper), "unarmed_punch");
    EXPECT_EQ(only(animator, arms), "unarmed_idle");
    // Four seconds later the fists come down.
    run_frames(animator, input, (4 * 64) + 16);
    EXPECT_EQ(clips_on(animator, arms), Names{});
    input.health = 90;
    run_frames(animator, input, 4);
    EXPECT_TRUE(shows(animator, upper, "hit_flinch"));
}

TEST(Layered, AHitCutsAnAttackShortAndFlinches) {
    Animator animator;
    AnimatorInput input = moving(0.0F, 0.0F);
    input.shown.main_hand = WeaponStyle::OneHanded;
    run_frames(animator, input, 8);
    input.shown.count_attack(WeaponStyle::OneHanded, 0.55F);
    run_frames(animator, input, 4);
    input.health = 90;
    run_frames(animator, input, 1);
    EXPECT_EQ(action_clip(animator.upper_action), "hit_flinch");
    // An attack and a hit seen in the same frame: the flinch.
    input.shown.count_attack(WeaponStyle::OneHanded, 0.55F);
    input.health = 80;
    run_frames(animator, input, 1);
    EXPECT_EQ(action_clip(animator.upper_action), "hit_flinch");
}

TEST(Layered, DodgesJumpsAndDeathTakeTheWholeBody) {
    Animator animator;
    AnimatorInput input = moving(0.0F, -6.0F);
    input.shown.main_hand = WeaponStyle::OneHanded;
    run_frames(animator, input, 16);
    input.shown.dodges = 1;
    input.shown.dodge_direction = {-1.0F, 0.0F};
    run_frames(animator, input, 12);
    EXPECT_EQ(only(animator, base), "dodge_left");
    EXPECT_EQ(clips_on(animator, arms), Names{}) << "no stance in a dodge";
    run_frames(animator, input, 32);
    EXPECT_EQ(only(animator, base), "run");
    // Up into the air, then down.
    AnimatorInput air = input;
    air.grounded = false;
    air.velocity.y = 5.0F;
    run_frames(animator, air, 2);
    EXPECT_EQ(action_clip(animator.base_action), "jump_start");
    run_frames(animator, air, 32);
    EXPECT_EQ(only(animator, base), "jump_air");
    AnimatorInput still = moving(0.0F, 0.0F);
    still.shown = input.shown;
    run_frames(animator, still, 2);
    EXPECT_EQ(action_clip(animator.base_action), "jump_land");
    // Death holds its last frame, the layers above fade away.
    still.health = 0;
    run_frames(animator, still, 3 * 64);
    EXPECT_EQ(only(animator, base), "death");
    EXPECT_EQ(clips_on(animator, arms), Names{});
    EXPECT_NEAR(animator.playing(base).at(0)->time, 3.0F, 0.1F) << "the clock runs; the engine holds the end";
    still.health = 100;
    run_frames(animator, still, 32);
    EXPECT_EQ(only(animator, base), "idle");
}

TEST(Layered, TheGuardRaisesThenHoldsAndCastsAndBuffsPlayOnTheUpperBody) {
    Animator animator;
    AnimatorInput input = moving(0.0F, 0.0F);
    input.shown.main_hand = WeaponStyle::OneHanded;
    input.shown.shield = true;
    input.guard_raised = true;
    run_frames(animator, input, 6);
    EXPECT_TRUE(shows(animator, upper, "block_raise"));
    run_frames(animator, input, 32);
    EXPECT_EQ(only(animator, upper), "block_hold");
    input.guard_raised = false;
    input.shown.abilities = 1;
    input.shown.ability = AbilityLook::Buff;
    run_frames(animator, input, 16);
    EXPECT_EQ(only(animator, upper), "buff");
    input.shown.abilities = 2;
    input.shown.ability = AbilityLook::Cast;
    run_frames(animator, input, 16);
    EXPECT_EQ(only(animator, upper), "cast");
}

TEST(Layered, AFrozenAnimatorKeepsItsPoseAndAPosedOneShowsOneClip) {
    Animator animator;
    run_frames(animator, moving(0.0F, -6.0F), 10);
    animator.frozen = true;
    const auto before = animator.playback(animations());
    run_frames(animator, moving(0.0F, -6.0F), 10);
    EXPECT_EQ(animator.playback(animations()), before);
    animator.posed = std::pair{std::string("death"), 1.4F};
    const auto posed = animator.playback(animations());
    ASSERT_EQ(posed.size(), 1U);
    EXPECT_EQ(posed[0].clip, "death");
    EXPECT_EQ(posed[0].time, 1.4F);
    EXPECT_FALSE(posed[0].mask.has_value());
}

TEST(Layered, ALayeredConfigNamesOnlyClipsItHas) {
    LayeredAnimations broken = animations();
    broken.sprint = "dash";
    const auto error = broken.validate();
    ASSERT_FALSE(error.has_value());
    EXPECT_NE(error.error().find("sprint: clip `dash`"), std::string::npos) << error.error();
    LayeredAnimations masks = animations();
    masks.upper_mask = "torso";
    const auto missing = masks.validate();
    ASSERT_FALSE(missing.has_value());
    EXPECT_NE(missing.error().find("mask `torso`"), std::string::npos) << missing.error();
}

TEST(Layered, ALayeredPlayerFacesItsLookPlaysFromTheClipFileAndIsNotHiddenDead) {
    CharacterVisualsConfig config;
    config.layered = body();
    VisualsApp game(config);
    const auto entity = game.player(0, {3.0F, 0.0F, 0.0F});
    game.app.world().add<gameplay_api::LookAngles>(entity, gameplay_api::LookAngles{.yaw = 0.5F});
    game.frame();
    game.frame();
    const auto visual = game.app.world().get<engine_api::CharacterVisual>(entity);
    EXPECT_EQ(visual.model, "models/body.glb");
    EXPECT_EQ(visual.animation.clips_from, "models/anims.glb");
    EXPECT_EQ(visual.animation.masks.size(), 2U);
    EXPECT_NEAR(visual.yaw, 0.5F + pi, 1e-5F);
    // Moving to its right at 3 m/s: the jog's right strafe.
    game.ok("assert.visuals_clip 0 base jog_strafe_right");
    game.ok("assert.visuals_clip 0 upper nothing");
    auto health = gameplay_api::Health::full(10);
    health.apply_damage(10);
    game.app.world().add<gameplay_api::Health>(entity, health);
    game.frame();
    game.frame();
    game.ok("assert.visuals_hidden 0 false");
    game.ok("assert.visuals_clip 0 base death");
    game.ok("visuals.pose 0 sword_slash 0.2");
    game.frame();
    const auto& posed = game.app.world().get<engine_api::CharacterVisual>(entity);
    ASSERT_EQ(posed.clips.size(), 1U);
    EXPECT_EQ(posed.clips[0].clip, "sword_slash");
    const std::string error = game.run("visuals.pose 0 fly 1");
    EXPECT_NE(error.find("there is no clip `fly`"), std::string::npos) << error;
}

// What a player wears (`ShownEquipment`) is drawn on its model, and taking the items off empties it.
TEST(Layered, APlayerWearsItsShownEquipment) {
    CharacterVisualsConfig config;
    config.layered = body();
    config.item_looks = {{.base = "sword",
                          .model = "items/sword.glb",
                          .mount = {.kind = engine_api::AttachmentMount::Kind::Joint, .joint = "socket_hand_r"}},
                         {.base = "shirt", .model = "items/shirt.glb", .hides = {"body_torso"}}};
    VisualsApp game(config);
    const auto entity = game.player(0);
    game.app.world().add<gameplay_api::ShownEquipment>(
        entity, gameplay_api::ShownEquipment{.worn = {{.slot = gameplay_api::EquipSlot::Chest, .base = "shirt"},
                                                      {.slot = gameplay_api::EquipSlot::MainHand, .base = "sword"}}});
    game.frame();
    const auto outfit = game.app.world().get<engine_api::CharacterOutfit>(entity);
    ASSERT_EQ(outfit.attachments.size(), 2U);
    EXPECT_EQ(outfit.attachments[1].model, "items/sword.glb");
    EXPECT_EQ(outfit.hidden_parts, Names{"body_torso"});
    game.app.world().add<gameplay_api::ShownEquipment>(entity);
    game.frame();
    EXPECT_EQ(game.app.world().get<engine_api::CharacterOutfit>(entity), engine_api::CharacterOutfit{});
}

TEST(Layered, ItemLooksNeedALayeredModelAndEachBaseOnce) {
    const ItemLook sword{.base = "sword", .model = "items/sword.glb"};
    CharacterVisualsConfig without_body;
    without_body.item_looks = {sword};
    const auto no_body = without_body.validate();
    ASSERT_FALSE(no_body.has_value());
    EXPECT_NE(no_body.error().find("layered"), std::string::npos);
    CharacterVisualsConfig twice;
    twice.layered = body();
    twice.item_looks = {sword, sword};
    const auto repeated = twice.validate();
    ASSERT_FALSE(repeated.has_value());
    EXPECT_NE(repeated.error().find("`sword` twice"), std::string::npos) << repeated.error();
}

// The hit reaction: a hit cancels every other clip and nothing new starts until the flinch has played out.
TEST(Layered, AHitCancelsADodgeAndNothingStartsOverTheFlinch) {
    Animator animator;
    AnimatorInput input = moving(0.0F, 0.0F);
    input.shown.main_hand = WeaponStyle::OneHanded;
    run_frames(animator, input, 8);
    input.shown.dodges = 1;
    run_frames(animator, input, 2);
    EXPECT_EQ(action_clip(animator.base_action), "dodge_forward");
    input.health = 90;
    run_frames(animator, input, 1);
    EXPECT_FALSE(animator.base_action.has_value()) << "the dodge is cancelled";
    EXPECT_EQ(action_clip(animator.upper_action), "hit_flinch");
    // An attack, a cast and a dodge counted during the flinch start nothing.
    input.shown.count_attack(WeaponStyle::OneHanded, 0.55F);
    input.shown.abilities += 1;
    input.shown.dodges += 1;
    run_frames(animator, input, 4);
    EXPECT_FALSE(animator.base_action.has_value());
    EXPECT_EQ(action_clip(animator.upper_action), "hit_flinch");
    EXPECT_EQ(only(animator, base), "idle");
    // The flinch (0.3 s) over: an attack plays again.
    run_frames(animator, input, 20);
    EXPECT_FALSE(animator.upper_action.has_value());
    input.shown.count_attack(WeaponStyle::OneHanded, 0.55F);
    run_frames(animator, input, 1);
    EXPECT_EQ(action_clip(animator.upper_action), "sword_slash");
}

}  // namespace
}  // namespace retreat::modules_character_visuals
