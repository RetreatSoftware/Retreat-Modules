// The commands about what this machine draws of monsters (port of the look commands of `commands.rs`): freezing and
// posing the animation, and asserting clips, glow, bodies, telegraphs, fragments and a special's parts. Looks only.
#include <algorithm>
#include <cmath>
#include <expected>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "commands.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_module_monsters/animate.hpp"
#include "retreat_module_monsters/state.hpp"
#include "shown.hpp"

namespace retreat::modules_monsters {

namespace {

using engine_api::CommandError;
using engine_api::CommandOutcome;
using engine_api::Entity;

std::expected<std::vector<Entity>, CommandError> shown_or_fail(World& world, const CommandArgs& args) {
    const auto spot = args.parse<std::string>(0, "spot");
    if (!spot) {
        return std::unexpected(spot.error());
    }
    std::vector<Entity> found = shown_monsters(world, *spot);
    if (found.empty()) {
        return std::unexpected(args.failure(std::format(
            "this machine draws no monster at spot `{}` (wait for it to appear or for its model's first frame)",
            *spot)));
    }
    return found;
}

// The monsters of the spot named by argument 0 (none is no error: a count is then 0).
std::expected<std::vector<Entity>, CommandError> monsters_of_spot(World& world, const CommandArgs& args) {
    const auto spot = args.parse<std::string>(0, "spot");
    if (!spot) {
        return std::unexpected(spot.error());
    }
    return shown_monsters(world, *spot);
}

bool listed(const std::vector<Entity>& monsters, Entity entity) {
    return std::ranges::find(monsters, entity) != monsters.end();
}

CommandResult shown_or_gone(const CommandArgs& args, bool shown, std::string_view what) {
    const auto expected = args.parse<std::string>(1, "shown|gone");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    if ((*expected == "shown" && shown) || (*expected == "gone" && !shown)) {
        return CommandOutcome::proceed();
    }
    if (*expected == "shown") {
        return std::unexpected(args.failure(std::format("this machine draws no {} of that spot", what)));
    }
    if (*expected == "gone") {
        return std::unexpected(args.failure(std::format("this machine still draws a {} of that spot", what)));
    }
    return std::unexpected(args.failure(std::format("expected shown or gone, got `{}`", *expected)));
}

// How many telegraph parts with marker `M` of the spot's monster this machine draws.
template <class M>
std::size_t count_mark_parts(World& world, const std::vector<Entity>& monsters) {
    std::size_t drawn = 0;
    for (const Entity part : world.holders_of<M>()) {
        const auto* of = world.try_get<const MonsterMarkOf>(part);
        drawn += of != nullptr && listed(monsters, of->monster) ? 1 : 0;
    }
    return drawn;
}

// `assert.monster_<what> <spot> <count>` of a marker `M`.
template <class M>
CommandResult assert_mark_count(World& world, const CommandArgs& args, std::string_view what) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::uint32_t>(1, "count");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto monsters = monsters_of_spot(world, args);
    if (!monsters) {
        return std::unexpected(monsters.error());
    }
    const std::size_t drawn = count_mark_parts<M>(world, *monsters);
    if (drawn != *expected) {
        return std::unexpected(args.failure(
            std::format("this machine draws {} {} of that spot's monster, expected {}", drawn, what, *expected)));
    }
    return CommandOutcome::proceed();
}

}  // namespace

// `monsters.freeze <spot|all> <on|off>`: the animation clock of those monsters on this machine stops (the pose holds
// for a picture) or runs again. Looks only.
CommandResult freeze_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto word = args.parse<std::string>(1, "on|off");
    if (!word) {
        return std::unexpected(word.error());
    }
    if (*word != "on" && *word != "off") {
        return std::unexpected(args.failure(std::format("expected on or off, got `{}`", *word)));
    }
    const auto shown = shown_or_fail(world, args);
    if (!shown) {
        return std::unexpected(shown.error());
    }
    for (const Entity entity : *shown) {
        auto* animator = world.try_get<MonsterAnimator>(entity);
        if (animator == nullptr) {
            return std::unexpected(
                args.failure("that monster has no animated model (a plain capsule or a tinted fox without clips)"));
        }
        animator->frozen = *word == "on";
    }
    return CommandOutcome::proceed();
}

// `monsters.pose <spot|all> <clip|off> [seconds]`: one clip alone on the whole body at a fixed time (a close-up of any
// clip), or back to the rules. Looks only.
CommandResult pose_command(World& world, const CommandArgs& args) {
    const auto clip = args.parse<std::string>(1, "clip");
    if (!clip) {
        return std::unexpected(clip.error());
    }
    float seconds = 0.0F;
    if (!args.rest(2).empty()) {
        const auto parsed = args.parse<float>(2, "seconds");
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        seconds = *parsed;
    }
    if (!(std::isfinite(seconds) && seconds >= 0.0F)) {
        return std::unexpected(
            args.failure(std::format("seconds must be 0 or more, got {}", engine_api::display_number(seconds))));
    }
    const auto shown = shown_or_fail(world, args);
    if (!shown) {
        return std::unexpected(shown.error());
    }
    for (const Entity entity : *shown) {
        auto* animator = world.try_get<MonsterAnimator>(entity);
        if (animator == nullptr) {
            return std::unexpected(args.failure("that monster has no animated model"));
        }
        if (*clip == "off") {
            animator->posed.reset();
        } else {
            animator->posed = std::pair{*clip, seconds};
        }
    }
    return CommandOutcome::proceed();
}

// `assert.monster_clip <spot> <base|head> <clip|nothing>`: on this machine, the strongest clip of that layer of the
// spot's monster (`nothing`: the layer plays nothing).
CommandResult assert_clip_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(3); !count) {
        return std::unexpected(count.error());
    }
    const auto layer_text = args.parse<std::string>(1, "layer");
    if (!layer_text) {
        return std::unexpected(layer_text.error());
    }
    const std::optional<MonsterLayer> layer = layer_from_word(*layer_text);
    if (!layer) {
        return std::unexpected(args.failure(std::format("layer is base or head, got `{}`", *layer_text)));
    }
    const auto expected = args.parse<std::string>(2, "clip");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto shown = shown_or_fail(world, args);
    if (!shown) {
        return std::unexpected(shown.error());
    }
    const auto* animator = world.try_get<const MonsterAnimator>(shown->front());
    if (animator == nullptr) {
        return std::unexpected(args.failure("that monster has no animated model"));
    }
    const MonsterLayerClip* playing = animator->strongest(*layer);
    bool matches = false;
    std::string actual = "nothing";
    if (playing == nullptr) {
        matches = *expected == "nothing";
    } else {
        actual = std::format("{} at {:.3f} s", playing->clip, playing->time);
        matches = actual.substr(0, actual.find(' ')) == *expected;
    }
    if (!matches) {
        return std::unexpected(
            args.failure(std::format("its {} layer plays {}, expected {}", layer_word(*layer), actual, *expected)));
    }
    return CommandOutcome::proceed();
}

// `assert.monster_body <spot> <shown|gone>`: whether this machine still draws a body of the spot (living, or dead while
// its death clip plays).
CommandResult assert_body_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto monsters = monsters_of_spot(world, args);
    if (!monsters) {
        return std::unexpected(monsters.error());
    }
    const auto expected = args.parse<std::string>(1, "shown|gone");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const bool shown = !monsters->empty();
    if ((*expected == "shown" && shown) || (*expected == "gone" && !shown)) {
        return CommandOutcome::proceed();
    }
    if (*expected == "shown") {
        return std::unexpected(args.failure("this machine draws no body of that spot"));
    }
    if (*expected == "gone") {
        return std::unexpected(args.failure("this machine still draws a body of that spot"));
    }
    return std::unexpected(args.failure(std::format("expected shown or gone, got `{}`", *expected)));
}

// `assert.monster_telegraph <spot> <shown|gone>`: whether this machine draws the ground telegraph of the spot's monster
// (an area kind winding up).
CommandResult assert_telegraph_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    if (const auto expected = args.parse<std::string>(1, "shown|gone"); !expected) {
        return std::unexpected(expected.error());
    }
    const auto monsters = monsters_of_spot(world, args);
    if (!monsters) {
        return std::unexpected(monsters.error());
    }
    bool shown = false;
    world.for_each_unordered<const MonsterTelegraphOf>(
        [&](Entity, const MonsterTelegraphOf& of) { shown = shown || listed(*monsters, of.monster); });
    return shown_or_gone(args, shown, "telegraph");
}

// `assert.monster_fragments <spot> <count>`: how many burst fragments of the spot's monster this machine has flying.
CommandResult assert_fragments_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::uint32_t>(1, "count");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto monsters = monsters_of_spot(world, args);
    if (!monsters) {
        return std::unexpected(monsters.error());
    }
    std::size_t flying = 0;
    world.for_each_unordered<const BurstFragment>(
        [&](Entity, const BurstFragment& fragment) { flying += listed(*monsters, fragment.monster) ? 1 : 0; });
    if (flying != *expected) {
        return std::unexpected(args.failure(
            std::format("this machine has {} fragments of that spot's monster, expected {}", flying, *expected)));
    }
    return CommandOutcome::proceed();
}

// `assert.monster_glow <spot> <material> <min> <max>`: the emissive multiple this machine gives that material of the
// spot's monster (1: its own glow, 0: dark) is within min and max.
CommandResult assert_glow_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(4); !count) {
        return std::unexpected(count.error());
    }
    const auto material = args.parse<std::string>(1, "material");
    if (!material) {
        return std::unexpected(material.error());
    }
    const auto min = args.parse<float>(2, "min");
    if (!min) {
        return std::unexpected(min.error());
    }
    const auto max = args.parse<float>(3, "max");
    if (!max) {
        return std::unexpected(max.error());
    }
    const auto shown = shown_or_fail(world, args);
    if (!shown) {
        return std::unexpected(shown.error());
    }
    const auto* glow = world.try_get<const engine_api::MaterialGlow>(shown->front());
    if (glow == nullptr) {
        return std::unexpected(
            args.failure("that monster has no material glow yet (no glow data, or no animated model)"));
    }
    const std::optional<float> factor = glow->factor_of(*material);
    if (!factor) {
        return std::unexpected(args.failure(std::format("its glow does not drive material `{}`", *material)));
    }
    if (!(*min <= *factor && *factor <= *max)) {
        return std::unexpected(
            args.failure(std::format("material `{}` glows at {:.3f}, expected {} to {}", *material, *factor,
                                     engine_api::display_number(*min), engine_api::display_number(*max))));
    }
    return CommandOutcome::proceed();
}

// `assert.monster_mark <spot> <shown|gone>`: whether this machine draws the marked-spot telegraph of the spot's
// monster's special (its start to its hit).
CommandResult assert_mark_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto monsters = monsters_of_spot(world, args);
    if (!monsters) {
        return std::unexpected(monsters.error());
    }
    bool shown = false;
    world.for_each_unordered<const MonsterMarkOf>(
        [&](Entity, const MonsterMarkOf& of) { shown = shown || listed(*monsters, of.monster); });
    return shown_or_gone(args, shown, "special mark");
}

// `assert.monster_marks <spot> <count>`: how many marked spots (circles) of the spot's monster's special this machine
// draws.
CommandResult assert_marks_command(World& world, const CommandArgs& args) {
    return assert_mark_count<MonsterMarkCircle>(world, args, "marked spots");
}

// `assert.monster_rocks <spot> <count>`: how many boulders of the spot's monster's special this machine draws now
// (falling before the hit, lying on the spots for rest_seconds after it).
CommandResult assert_rocks_command(World& world, const CommandArgs& args) {
    return assert_mark_count<MonsterRock>(world, args, "falling rocks");
}

// `assert.monster_dust <spot> <count>`: how many impact dust bursts of the spot's monster's special this machine draws
// now (one per spot, from the hit for the rockfall's dust_seconds).
CommandResult assert_dust_command(World& world, const CommandArgs& args) {
    return assert_mark_count<MonsterDust>(world, args, "impact dust bursts");
}

// `assert.monster_crystals <spot> <count>`: how many erupting crystals of the spot's monster's special this machine
// draws now (rising at each spot's hit, standing rest_seconds after it).
CommandResult assert_crystals_command(World& world, const CommandArgs& args) {
    return assert_mark_count<MonsterCrystal>(world, args, "erupting crystals");
}

// `assert.monster_shockwave <spot> <shown|gone>`: whether this machine draws the expanding shockwave ring of the spot's
// monster's special now.
CommandResult assert_shockwave_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto monsters = monsters_of_spot(world, args);
    if (!monsters) {
        return std::unexpected(monsters.error());
    }
    return shown_or_gone(args, count_mark_parts<MonsterShockwaveRing>(world, *monsters) > 0, "shockwave ring");
}

}  // namespace retreat::modules_monsters
