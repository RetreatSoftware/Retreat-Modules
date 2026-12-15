// `assert.visuals_*` (what a script can check without looking at the picture), `visuals.freeze` and `visuals.pose`
// (port of `commands.rs`).
#include <cmath>
#include <expected>
#include <format>
#include <optional>
#include <string>

#include "retreat_coresdk_math/trig.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/roster.hpp"
#include "retreat_module_character_visuals/config.hpp"
#include "retreat_module_character_visuals/locomotion.hpp"
#include "systems.hpp"

namespace retreat::modules_character_visuals {

namespace {

using engine_api::CommandArgs;
using engine_api::CommandError;
using engine_api::CommandOutcome;
using engine_api::CommandResult;
using engine_api::Entity;
using engine_api::World;
using gameplay_api::PlayerId;

[[nodiscard]] std::optional<Entity> player_entity(World& world, PlayerId player) {
    std::optional<Entity> found;
    world.for_each_named_in_name_order<const PlayerId>([&](Entity entity, const PlayerId& id) {
        if (!found && id == player && !world.has<engine_api::RetiredEntity>(entity)) {
            found = entity;
        }
    });
    return found;
}

[[nodiscard]] std::expected<PlayerId, CommandError> number_arg(const CommandArgs& args) {
    const auto id = args.parse<std::uint32_t>(0, "player");
    if (!id) {
        return std::unexpected(id.error());
    }
    return PlayerId{.value = *id};
}

// The player argument: a player number, or `me` for this machine's player.
[[nodiscard]] std::expected<PlayerId, CommandError> player_arg(World& world, const CommandArgs& args) {
    const auto text = args.parse<std::string>(0, "player");
    if (!text) {
        return std::unexpected(text.error());
    }
    if (*text == "me") {
        const auto local = gameplay_api::local_player_id(world.resource<engine_api::NetLocalClient>(),
                                                         world.resource<gameplay_api::SoloPlayer>());
        if (!local) {
            return std::unexpected(args.failure("this machine has no player (`me` needs one)"));
        }
        return *local;
    }
    const auto id = engine_api::parse_command_value<std::uint32_t>(*text);
    if (!id) {
        return std::unexpected(args.failure(std::format("<player> must be a number or `me`, got `{}`", *text)));
    }
    return PlayerId{.value = *id};
}

struct Looks {
    VisualMotion motion;
    coresdk_math::Vec3 color;
};

[[nodiscard]] std::expected<Looks, CommandError> looks_of(World& world, const CommandArgs& args, PlayerId player) {
    if (const auto entity = player_entity(world, player)) {
        const auto* motion = world.try_get<VisualMotion>(*entity);
        const auto* color = world.try_get<engine_api::EntityColor>(*entity);
        if (motion != nullptr && color != nullptr) {
            return Looks{.motion = *motion, .color = color->color};
        }
    }
    return std::unexpected(args.failure(
        std::format("player {} has no looks yet (they are set in the frame after it appears)", player.value)));
}

CommandResult assert_state_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto player = number_arg(args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto expected = args.parse<std::string>(1, "state");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto looks = looks_of(world, args, *player);
    if (!looks) {
        return std::unexpected(looks.error());
    }
    if (locomotion_name(looks->motion.doing) != *expected) {
        return std::unexpected(args.failure(std::format("player {} is shown as `{}`, expected `{}`", player->value,
                                                        locomotion_name(looks->motion.doing), *expected)));
    }
    return CommandOutcome::proceed();
}

CommandResult assert_facing_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(3); !count) {
        return std::unexpected(count.error());
    }
    const auto player = number_arg(args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto expected = args.parse<float>(1, "yaw");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto tolerance = args.parse<float>(2, "tolerance");
    if (!tolerance) {
        return std::unexpected(tolerance.error());
    }
    const auto looks = looks_of(world, args, *player);
    if (!looks) {
        return std::unexpected(looks.error());
    }
    // The shorter way round the circle.
    const float turn = looks->motion.facing - *expected;
    const float difference = std::abs(coresdk_math::arctangent2(coresdk_math::sine(turn), coresdk_math::cosine(turn)));
    if (std::isnan(difference) || difference > *tolerance) {
        return std::unexpected(
            args.failure(std::format("player {} faces {}, expected {} within {}", player->value,
                                     engine_api::display_number(looks->motion.facing),
                                     engine_api::display_number(*expected), engine_api::display_number(*tolerance))));
    }
    return CommandOutcome::proceed();
}

CommandResult assert_color_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto player = number_arg(args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto number = args.parse<std::uint32_t>(1, "color number");
    if (!number) {
        return std::unexpected(number.error());
    }
    const auto looks = looks_of(world, args, *player);
    if (!looks) {
        return std::unexpected(looks.error());
    }
    const auto& roster = world.resource<gameplay_api::PlayerRoster>().entries;
    const bool matches = *number < roster.size() && roster[*number].color.r == looks->color.x &&
                         roster[*number].color.g == looks->color.y && roster[*number].color.b == looks->color.z;
    if (!matches) {
        return std::unexpected(args.failure(
            std::format("player {} does not have color {} of the roster's {}", player->value, *number, roster.size())));
    }
    return CommandOutcome::proceed();
}

CommandResult assert_hidden_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto player = number_arg(args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto expected = args.parse<bool>(1, "hidden");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto entity = player_entity(world, *player);
    if (!entity) {
        return std::unexpected(args.failure(std::format("there is no player {}", player->value)));
    }
    const bool hidden = world.has<engine_api::HideVisuals>(*entity);
    if (hidden != *expected) {
        return std::unexpected(
            args.failure(std::format("player {} hidden is {}, expected {}", player->value, hidden, *expected)));
    }
    return CommandOutcome::proceed();
}

// The animator of a player's layered character.
[[nodiscard]] std::expected<Animator*, CommandError> animator_of(World& world, const CommandArgs& args,
                                                                 PlayerId player) {
    if (!world.resource<CharacterVisualsConfig>().layered) {
        return std::unexpected(
            args.failure("the characters are not layered (`CharacterVisualsConfig::layered` is not set)"));
    }
    const auto entity = player_entity(world, player);
    Animator* animator = entity ? world.try_get<Animator>(*entity) : nullptr;
    if (animator == nullptr) {
        return std::unexpected(args.failure(std::format(
            "player {} has no animation yet (it starts in the frame after the character appears)", player.value)));
    }
    return animator;
}

// `visuals.freeze <player|me> <on|off>`: stops (or restarts) a layered character's animation clock, so its pose holds
// for a picture.
CommandResult freeze_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto player = player_arg(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto word = args.parse<std::string>(1, "on|off");
    if (!word) {
        return std::unexpected(word.error());
    }
    if (*word != "on" && *word != "off") {
        return std::unexpected(args.failure(std::format("give on or off, got `{}`", *word)));
    }
    const auto animator = animator_of(world, args, *player);
    if (!animator) {
        return std::unexpected(animator.error());
    }
    (*animator)->frozen = *word == "on";
    return CommandOutcome::proceed();
}

// `visuals.pose <player|me> <clip|off> [seconds]`: shows one clip alone on the whole body at a fixed time (a close-up
// of any clip, also one the rules would not pick now), or goes back to the rules.
CommandResult pose_command(World& world, const CommandArgs& args) {
    const auto player = player_arg(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto clip = args.parse<std::string>(1, "clip");
    if (!clip) {
        return std::unexpected(clip.error());
    }
    const bool off = *clip == "off";
    if (const auto count = args.expect_count(off ? 2 : 3); !count) {
        return std::unexpected(count.error());
    }
    float seconds = 0.0F;
    if (!off) {
        const auto parsed = args.parse<float>(2, "seconds");
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        seconds = *parsed;
        const auto& config = world.resource<CharacterVisualsConfig>();
        if (config.layered && config.layered->animations.clip(*clip) == nullptr) {
            return std::unexpected(args.failure(std::format("there is no clip `{}`", *clip)));
        }
        if (!(std::isfinite(seconds) && seconds >= 0.0F)) {
            return std::unexpected(
                args.failure(std::format("seconds must be 0 or more, got {}", engine_api::display_number(seconds))));
        }
    }
    const auto animator = animator_of(world, args, *player);
    if (!animator) {
        return std::unexpected(animator.error());
    }
    if (off) {
        (*animator)->posed.reset();
    } else {
        (*animator)->posed = std::pair{*clip, seconds};
    }
    return CommandOutcome::proceed();
}

// `assert.visuals_clip <player|me> <base|arms|upper> <clip|nothing>`: the clip shows on that layer now (with weight
// above 0), or the layer shows nothing.
CommandResult assert_clip_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(3); !count) {
        return std::unexpected(count.error());
    }
    const auto player = player_arg(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto name = args.parse<std::string>(1, "layer");
    if (!name) {
        return std::unexpected(name.error());
    }
    const auto expected = args.parse<std::string>(2, "clip");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    std::optional<AnimationLayer> layer;
    for (const AnimationLayer candidate : animation_layers) {
        if (layer_name(candidate) == *name) {
            layer = candidate;
        }
    }
    if (!layer) {
        return std::unexpected(args.failure(std::format("<layer> must be base, arms or upper, got `{}`", *name)));
    }
    const auto animator = animator_of(world, args, *player);
    if (!animator) {
        return std::unexpected(animator.error());
    }
    std::string playing;
    bool found = false;
    for (const LayerClip* entry : (*animator)->playing(*layer)) {
        found = found || entry->clip == *expected;
        playing += std::format("{}{} ({})", playing.empty() ? "" : ", ", entry->clip,
                               engine_api::display_fixed(entry->weight, 2));
    }
    if (*expected == "nothing") {
        found = playing.empty();
    }
    if (!found) {
        return std::unexpected(
            args.failure(std::format("player {} shows {} on its {} layer, expected {}", player->value,
                                     playing.empty() ? "nothing" : playing, *name, *expected)));
    }
    return CommandOutcome::proceed();
}

}  // namespace

void register_visual_commands(engine_api::App& app) {
    engine_api::register_command(app, "assert.visuals_state", "assert.visuals_state <player> <idle|walk|run|air>",
                                 &assert_state_command);
    engine_api::register_command(app, "assert.visuals_facing", "assert.visuals_facing <player> <yaw> <tolerance>",
                                 &assert_facing_command);
    engine_api::register_command(app, "assert.visuals_color", "assert.visuals_color <player> <color number>",
                                 &assert_color_command);
    engine_api::register_command(app, "assert.visuals_hidden", "assert.visuals_hidden <player> <true|false>",
                                 &assert_hidden_command);
    engine_api::register_command(app, "visuals.freeze", "visuals.freeze <player|me> <on|off>", &freeze_command);
    engine_api::register_command(app, "visuals.pose", "visuals.pose <player|me> <clip|off> [seconds]", &pose_command);
    engine_api::register_command(app, "assert.visuals_clip",
                                 "assert.visuals_clip <player|me> <base|arms|upper> <clip|nothing>",
                                 &assert_clip_command);
}

}  // namespace retreat::modules_character_visuals
