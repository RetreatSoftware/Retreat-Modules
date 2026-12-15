// `hud.scoreboard` and `assert.hud_*` (port of commands.rs).
#include <expected>
#include <format>
#include <string>

#include "internal.hpp"
#include "retreat_engine_api/ui_hud.hpp"

namespace retreat::modules_combat_hud {

namespace {

std::expected<const engine_api::HudState*, engine_api::CommandError> widget(engine_api::World& world,
                                                                            const engine_api::CommandArgs& args) {
    const auto id = args.parse<std::string>(0, "widget");
    if (!id) {
        return std::unexpected(id.error());
    }
    const engine_api::HudState* state = world.resource<engine_api::UiHud>().widget(*id);
    if (state == nullptr) {
        return std::unexpected(args.failure(std::format("there is no HUD widget `{}`", *id)));
    }
    return state;
}

// The words of `text` with one space between them.
std::string words(const std::string& text) {
    std::string joined;
    bool gap = false;
    for (const char letter : text) {
        if (letter == ' ' || letter == '\t' || letter == '\n' || letter == '\r') {
            gap = !joined.empty();
            continue;
        }
        if (gap) {
            joined += ' ';
            gap = false;
        }
        joined += letter;
    }
    return joined;
}

}  // namespace

// `hud.scoreboard <on|off>`: keeps the scoreboard up without a held button.
engine_api::CommandResult scoreboard_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto counted = args.expect_count(1); !counted) {
        return std::unexpected(counted.error());
    }
    const auto word = args.parse<std::string>(0, "on|off");
    if (!word) {
        return std::unexpected(word.error());
    }
    if (*word != "on" && *word != "off") {
        return std::unexpected(args.failure(std::format("expected `on` or `off`, got `{}`", *word)));
    }
    world.resource<ScoreboardSwitch>().on = *word == "on";
    return engine_api::CommandOutcome::proceed();
}

engine_api::CommandResult assert_shown_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto counted = args.expect_count(2); !counted) {
        return std::unexpected(counted.error());
    }
    const auto expected = args.parse<bool>(1, "shown");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto state = widget(world, args);
    if (!state) {
        return std::unexpected(state.error());
    }
    if ((*state)->visible != *expected) {
        return std::unexpected(args.failure(
            std::format("widget `{}` shown is {}, expected {}", (*state)->widget.id, (*state)->visible, *expected)));
    }
    return engine_api::CommandOutcome::proceed();
}

// `assert.hud_text <widget> <words...>`: shown with these words, however they are spaced.
engine_api::CommandResult assert_text_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    std::string expected;
    for (const std::string& word : args.rest(1)) {
        expected += expected.empty() ? "" : " ";
        expected += word;
    }
    const auto state = widget(world, args);
    if (!state) {
        return std::unexpected(state.error());
    }
    if (!(*state)->visible || words((*state)->text) != expected) {
        return std::unexpected(
            args.failure(std::format("widget `{}` is {} with `{}`, expected it shown with `{}`", (*state)->widget.id,
                                     (*state)->visible ? "shown" : "hidden", (*state)->text, expected)));
    }
    return engine_api::CommandOutcome::proceed();
}

}  // namespace retreat::modules_combat_hud
