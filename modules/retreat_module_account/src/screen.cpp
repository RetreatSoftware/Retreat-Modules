// What this machine's player sees: which screen (pure `account_screen`), its panels and text lines, and the local
// commands of the character list (picking is local; Play and Delete go through the routing rule like every account
// change).
#include <algorithm>
#include <format>
#include <string>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/analog_input.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/ui_grid.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/local_player.hpp"

namespace retreat::modules_account {

namespace {

namespace api = engine_api;

constexpr const char* login_panel = "account_login";
constexpr const char* characters_panel = "account_characters";
constexpr const char* playing_panel = "account_playing";
// Sorts before the list lines (widgets at one anchor stack in id order).
constexpr const char* title_widget = "account_header";
constexpr const char* notice_widget = "account_notice";
// The list lines are `account_line_0` .. one per allowed character.
constexpr const char* line_widget_prefix = "account_line_";

[[nodiscard]] const char* screen_word(AccountScreen screen) {
    switch (screen) {
        case AccountScreen::Login:
            return "login";
        case AccountScreen::Joining:
            return "joining";
        case AccountScreen::Characters:
            return "characters";
        case AccountScreen::Playing:
            return "playing";
    }
    return "login";
}

struct LocalSession {
    api::Entity entity{};
    AccountSession session;
};

// This machine's session, if the server opened one.
std::optional<LocalSession> local_session(api::World& world) {
    const auto local = gameplay_api::local_player_id(world.resource<api::NetLocalClient>(),
                                                     world.resource<gameplay_api::SoloPlayer>());
    if (!local) {
        return std::nullopt;
    }
    const auto entity = detail::session_of(world, *local);
    if (!entity) {
        return std::nullopt;
    }
    return LocalSession{.entity = *entity, .session = detail::session_copy(world, *entity)};
}

struct LocalScreen {
    AccountScreen screen = AccountScreen::Login;
    std::optional<LocalSession> session;
};

LocalScreen local_screen(api::World& world) {
    LocalScreen found;
    found.session = local_session(world);
    const bool sent = world.resource<detail::AccountPicker>().login_sent.has_value();
    found.screen = account_screen(found.session ? &found.session->session : nullptr, sent);
    return found;
}

void check(const std::expected<void, std::string>& result) {
    if (!result) {
        throw api::FatalError(result.error());
    }
}

// Shows or hides `panel` only when that changes (a change rebuilds the UI).
void show_panel(api::World& world, const char* panel, bool shown) {
    auto& panels = world.resource<api::UiPanels>();
    if (panels.is_visible(panel) != shown) {
        check(panels.set_visible(panel, shown));
    }
}

// Shows or hides one entry only when that changes.
void show_entry(api::World& world, const char* panel, const char* entry, bool shown) {
    auto& panels = world.resource<api::UiPanels>();
    const auto entries = panels.visible_entries(panel);
    const bool is_shown = std::ranges::any_of(entries, [&](const api::UiButtonEntry& e) { return e.id == entry; });
    if (is_shown != shown) {
        check(shown ? panels.show_entry(panel, entry) : panels.hide_entry(panel, entry));
    }
}

// Sets a text widget only when its text or visibility changes.
void set_line(api::World& world, const std::string& id, const std::string& text) {
    auto& hud = world.resource<api::UiHud>();
    const bool visible = !text.empty();
    const api::HudState* state = hud.widget(id);
    if (state != nullptr && state->text == text && state->visible == visible) {
        return;
    }
    check(hud.set_text(id, text));
    check(hud.set_visible(id, visible));
}

}  // namespace

AccountScreen account_screen(const AccountSession* session, bool login_sent) {
    if (session != nullptr) {
        return session->playing.has_value() ? AccountScreen::Playing : AccountScreen::Characters;
    }
    return login_sent ? AccountScreen::Joining : AccountScreen::Login;
}

namespace detail {

void register_screens(api::App& app, const AccountConfig& config) {
    api::register_panel(
        app, {.id = login_panel,
              .title = "Log in",
              .anchor = api::PanelAnchor::Center,
              .direction = api::PanelDirection::Column,
              .entries = {{.id = "log_in", .label = "Log in", .command_line = "ui.submit_field account_login name"}},
              .visible = false});
    api::register_text_fields(
        app, login_panel,
        {{.id = "name",
          .placeholder = "Your name",
          .max_chars = 32,
          .submit_command = "account.login",
          .clear_on_submit = false,
          // "Log in" (or Enter) with no name says so instead of doing nothing (decided 2026-11-29).
          .empty_submit_line = "account.show_notice Type a name first, then press Log in"}});
    api::register_panel(app,
                        {.id = characters_panel,
                         .title = "Characters",
                         .anchor = api::PanelAnchor::Center,
                         .direction = api::PanelDirection::Column,
                         .entries = {{.id = "create",
                                      .label = "Create character",
                                      .command_line = "ui.submit_field account_characters new_name"},
                                     {.id = "previous", .label = "Previous", .command_line = "account.pick_previous"},
                                     {.id = "next", .label = "Next", .command_line = "account.pick_next"},
                                     {.id = "play", .label = "Play", .command_line = "account.play_picked"},
                                     {.id = "delete", .label = "Delete", .command_line = "account.delete_picked"},
                                     {.id = "sign_out", .label = "Sign out", .command_line = "account.sign_out"}},
                         .visible = false});
    api::register_text_fields(
        app, characters_panel,
        {{.id = "new_name",
          .placeholder = "New character name",
          .max_chars = 32,
          .submit_command = "account.create",
          .clear_on_submit = true,
          .empty_submit_line =
              "account.show_notice Type a name for the new character first, then press Create character"}});
    // The pause menu of a playing character: opened by Escape (`account.toggle_pause_menu`), it holds Log out, so the
    // HUD carries no log out button.
    api::register_panel(app,
                        {.id = playing_panel,
                         .title = "Paused",
                         .anchor = api::PanelAnchor::Center,
                         .direction = api::PanelDirection::Column,
                         .entries = {{.id = "resume", .label = "Resume", .command_line = "account.toggle_pause_menu"},
                                     {.id = "log_out", .label = "Log out", .command_line = "account.logout"}},
                         .visible = false});
    const auto text = [](std::string id, api::HudAnchor anchor, float font_size) {
        return api::HudWidget{
            .id = std::move(id), .anchor = anchor, .kind = api::HudKind::text(font_size), .visible = false};
    };
    api::register_hud_widget(app, text(title_widget, api::HudAnchor::TopCenter, 24.0F));
    api::register_hud_widget(app, text(notice_widget, api::HudAnchor::BottomCenter, 20.0F));
    for (std::size_t line = 0; line < config.max_characters; ++line) {
        api::register_hud_widget(app,
                                 text(line_widget_prefix + std::to_string(line), api::HudAnchor::TopCenter, 20.0F));
    }
}

void show_screen(api::World& world) {
    const LocalScreen local = local_screen(world);
    show_panel(world, login_panel, local.screen == AccountScreen::Login);
    show_panel(world, characters_panel, local.screen == AccountScreen::Characters);
    if (local.screen != AccountScreen::Playing) {
        world.resource<AccountPicker>().pause_menu_open = false;
    }
    show_panel(world, playing_panel, world.resource<AccountPicker>().pause_menu_open);
    const AccountConfig config = world.resource<AccountConfig>();
    const AccountPicker& picker = world.resource<AccountPicker>();
    const std::string local_notice = picker.local_notice;
    const std::string login_sent = picker.login_sent.value_or("");
    // Empty before a session: the login and joining screens read none of it.
    const auto shown = local.session.value_or(typename decltype(local.session)::value_type{});
    const std::size_t count = shown.session.characters.size();
    const std::size_t picked = std::min(picker.picked, count > 0 ? count - 1 : 0);
    std::string title;
    std::string notice;
    switch (local.screen) {
        case AccountScreen::Login:
            title = "Log in with a name (no password: development login)";
            notice = local_notice;
            break;
        case AccountScreen::Joining:
            title = std::format("Logging in as {}...", login_sent);
            notice = local_notice;
            break;
        case AccountScreen::Characters:
            title = std::format("{}: {} of {} characters in world {}", shown.session.account.value,
                                shown.session.characters.size(), config.max_characters, shown.session.world);
            notice = local_notice.empty() ? shown.session.notice : local_notice;
            break;
        case AccountScreen::Playing:
            // Nothing names the player while playing: the screen is the game's.
            notice = shown.session.notice;
            break;
    }
    set_line(world, title_widget, title);
    set_line(world, notice_widget, notice);
    const bool listing = local.screen == AccountScreen::Characters;
    for (std::size_t index = 0; index < config.max_characters; ++index) {
        std::string line;
        if (listing && index < count) {
            line = std::format("{} {}", index == picked ? ">" : " ", shown.session.characters[index].name);
        }
        set_line(world, line_widget_prefix + std::to_string(index), line);
    }
    // Buttons that need a character, or a choice between two, are not shown without one.
    show_entry(world, characters_panel, "play", count > 0);
    show_entry(world, characters_panel, "delete", count > 0);
    show_entry(world, characters_panel, "previous", count > 1);
    show_entry(world, characters_panel, "next", count > 1);
    show_entry(world, characters_panel, "create", count < config.max_characters);
    // Signing out works without a network only (a client's login is its connection's identity).
    const bool solo = !world.resource<api::NetInputQueue>().accepting;
    show_entry(world, characters_panel, "sign_out", solo);
}

namespace {

struct Picked {
    api::Entity entity{};
    AccountSession session;
    gameplay_api::CharacterId character;
};

// The local session and the picked character, or an error for the player.
std::expected<Picked, api::CommandError> picked_character(api::World& world, const api::CommandArgs& args) {
    auto local = local_session(world);
    if (!local) {
        return std::unexpected(args.failure("nobody is logged in on this machine"));
    }
    const std::size_t picked = world.resource<AccountPicker>().picked;
    const auto& characters = local->session.characters;
    if (characters.empty()) {
        return std::unexpected(args.failure("this account has no character yet; create one first"));
    }
    const gameplay_api::CharacterId id = characters[std::min(picked, characters.size() - 1)].id;
    return Picked{.entity = local->entity, .session = std::move(local->session), .character = id};
}

api::CommandResult move_pick(api::World& world, const api::CommandArgs& args, std::ptrdiff_t step) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    const auto local = local_session(world);
    const std::size_t count = local ? local->session.characters.size() : 0;
    if (count == 0) {
        return std::unexpected(args.failure("this account has no character yet; create one first"));
    }
    auto& picker = world.resource<AccountPicker>();
    const auto current = static_cast<std::ptrdiff_t>(std::min(picker.picked, count - 1));
    const auto size = static_cast<std::ptrdiff_t>(count);
    picker.picked = static_cast<std::size_t>(((current + step) % size + size) % size);
    picker.delete_armed = std::nullopt;
    picker.local_notice.clear();
    return api::CommandOutcome::proceed();
}

}  // namespace

api::CommandResult pick_next_command(api::World& world, const api::CommandArgs& args) {
    return move_pick(world, args, 1);
}

api::CommandResult pick_previous_command(api::World& world, const api::CommandArgs& args) {
    return move_pick(world, args, -1);
}

api::CommandResult play_picked_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    const auto picked = picked_character(world, args);
    if (!picked) {
        return std::unexpected(picked.error());
    }
    world.resource<AccountPicker>().delete_armed = std::nullopt;
    switch (gameplay_api::route(world)) {
        case gameplay_api::Route::SendToServer:
            send_to_server(world, "account.play " + picked->character.value);
            break;
        case gameplay_api::Route::Ignore:
            break;
        case gameplay_api::Route::Decide:
            if (const auto played = play_character(world, picked->session.player, picked->entity, picked->character);
                !played) {
                return std::unexpected(args.failure(played.error()));
            }
            break;
    }
    return api::CommandOutcome::proceed();
}

api::CommandResult delete_picked_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    const auto picked = picked_character(world, args);
    if (!picked) {
        return std::unexpected(picked.error());
    }
    const auto armed = world.resource<AccountPicker>().delete_armed;
    if (armed != std::optional<gameplay_api::CharacterId>(picked->character)) {
        const CharacterSummary* listed = picked->session.character(picked->character);
        const std::string name = listed != nullptr ? listed->name : picked->character.value;
        auto& picker = world.resource<AccountPicker>();
        picker.delete_armed = picked->character;
        picker.local_notice = std::format("Press Delete again to delete {} for ever", name);
        return api::CommandOutcome::proceed();
    }
    {
        auto& picker = world.resource<AccountPicker>();
        picker.delete_armed = std::nullopt;
        picker.local_notice.clear();
        picker.picked = 0;
    }
    switch (gameplay_api::route(world)) {
        case gameplay_api::Route::SendToServer:
            send_to_server(world, "account.delete " + picked->character.value);
            break;
        case gameplay_api::Route::Ignore:
            break;
        case gameplay_api::Route::Decide:
            if (const auto deleted = delete_listed_character(world, picked->entity, picked->character); !deleted) {
                return std::unexpected(args.failure(deleted.error()));
            }
            break;
    }
    return api::CommandOutcome::proceed();
}

api::CommandResult show_notice_command(api::World& world, const api::CommandArgs& args) {
    std::string text;
    for (const std::string& word : args.rest(0)) {
        text += text.empty() ? word : " " + word;
    }
    if (text.empty()) {
        return std::unexpected(args.failure("give the text to show after the command"));
    }
    world.resource<AccountPicker>().local_notice = std::move(text);
    return api::CommandOutcome::proceed();
}

api::CommandResult assert_screen_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::string>(0, "screen");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const std::string actual = screen_word(local_screen(world).screen);
    if (actual == *expected) {
        return api::CommandOutcome::proceed();
    }
    return std::unexpected(
        args.failure(std::format("this machine shows the {} screen, expected {}", actual, *expected)));
}

api::CommandResult toggle_pause_menu_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    if (local_screen(world).screen != AccountScreen::Playing) {
        return api::CommandOutcome::proceed();
    }
    const auto* grids = world.try_resource<api::UiGrids>();
    const bool windows_open = grids != nullptr && !grids->views().empty();
    const bool open = world.resource<AccountPicker>().pause_menu_open;
    if (windows_open && !open) {
        return api::CommandOutcome::proceed();
    }
    world.resource<AccountPicker>().pause_menu_open = !open;
    if (!open) {
        if (auto* cursor = world.try_resource<api::CursorCapture>()) {
            // The pointer is needed to press the buttons.
            cursor->wanted = false;
        }
    }
    return api::CommandOutcome::proceed();
}

}  // namespace detail

}  // namespace retreat::modules_account
