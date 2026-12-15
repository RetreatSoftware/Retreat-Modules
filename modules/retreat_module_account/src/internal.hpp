// What the account module's source files share (not public: the public surface is `retreat_module_account/module.hpp`).
#pragma once

#include <expected>
#include <optional>
#include <string>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_account/module.hpp"

namespace retreat::modules_account::detail {

// The player id of the solo player (a game without a network).
inline constexpr gameplay_api::PlayerId solo_player{.value = 0};

// This machine's local list state (not shared, not simulated).
struct AccountPicker {
    // Index of the picked character in the session's list.
    std::size_t picked = 0;
    // The character a first press of Delete chose; a second press deletes it.
    std::optional<gameplay_api::CharacterId> delete_armed;
    // The login name a network client sent.
    std::optional<std::string> login_sent;
    // Whether this machine shows the pause menu (only while playing).
    bool pause_menu_open = false;
    // What this machine says before the server answers (a bad name, "press Delete again").
    std::string local_notice;
};

// ---- sessions (session.cpp) ----

// The live session entity of `player`.
[[nodiscard]] std::optional<engine_api::Entity> session_of(engine_api::World& world, gameplay_api::PlayerId player);
// A copy of the session on `entity`.
[[nodiscard]] AccountSession session_copy(engine_api::World& world, engine_api::Entity entity);
// Starts the session of `player` as `account`, listing its characters in this world. Needs the server's records.
[[nodiscard]] std::expected<void, std::string> open_session(engine_api::World& world, gameplay_api::PlayerId player,
                                                            gameplay_api::AccountId account);
// FixedUpdate systems, in this order, before `gameplay.act`.
void move_sessions_of_rejoined_players(engine_api::World& world);
void open_sessions_of_joined_clients(engine_api::World& world);
void close_sessions_of_left_clients(engine_api::World& world);

// ---- commands (commands.cpp) ----

// Sends `line` to the server as this player's input.
void send_to_server(engine_api::World& world, std::string line);
// Starts playing `character` of `player`'s session: the shared rule of `account.play` and `account.play_picked`. The
// error is for the player.
[[nodiscard]] std::expected<void, std::string> play_character(engine_api::World& world, gameplay_api::PlayerId player,
                                                              engine_api::Entity entity,
                                                              const gameplay_api::CharacterId& character);
// Deletes `character` of the session on `entity`: the shared rule of `account.delete` and `account.delete_picked`.
[[nodiscard]] std::expected<void, std::string> delete_listed_character(engine_api::World& world,
                                                                       engine_api::Entity entity,
                                                                       const gameplay_api::CharacterId& character);

engine_api::CommandResult login_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult world_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult sign_out_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult create_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult play_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult logout_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult delete_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_characters_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_playing_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_played_command(engine_api::World& world, const engine_api::CommandArgs& args);

// ---- screens (screen.cpp) ----

// Registers the panels, their fields and the text lines (one list line per allowed character).
void register_screens(engine_api::App& app, const AccountConfig& config);
// Every frame: keeps the panels and lines in step with this machine's screen.
void show_screen(engine_api::World& world);
engine_api::CommandResult pick_next_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult pick_previous_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult play_picked_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult delete_picked_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult show_notice_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_screen_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult toggle_pause_menu_command(engine_api::World& world, const engine_api::CommandArgs& args);

}  // namespace retreat::modules_account::detail
