// Accounts and characters (port of `crates/retreat_module_account`): a dev login by name (no password, until platform
// accounts exist), one account with several characters, each bound to the world (the server) it was made on; create,
// list, play, log out and delete characters. Saved in the server's records (`RecordStore`), never on a client.
//
// **Login.** On a network client the login name is the identity token of the client's hello (`NetClientIdentity`, the
// client waits for it): `account.login <name>` sets it and the client joins. The server's identity check
// (`DevNameLogin`, inserted by `install_account`) lets the name in as player id `dev:<lowercase name>`; one connection
// per player id is the engine's rule, so logging in again elsewhere takes over. Without a network
// `account.login <name>` logs in the solo player (id 0) directly.
//
// **Where things are decided.** Every `account.*` command that changes an account follows the contract's routing rule
// (`route`): typed or pressed on a network client it is sent to the server and does nothing else; a client's own
// prediction of it does nothing; on the server (or without a network) it acts, for the player who sent it (the
// connection's client id, never a name in the line). Refusals (a taken name, too many characters) are shown to that
// player as the session's notice.
//
// **Shared state.** Each logged-in player has a session entity `account/<player>` with `AccountSession` (account,
// world, characters, the one being played, a notice). Every client receives every session (the engine has no
// per-client state for it; the lists hold names only).
//
// **Records** (one part `account` per owner): `account/<account>` holds the character list and the next character
// number; `character/<id>` holds name, account and world; `world/<world>` holds the character names taken in that world
// (names are unique per world, ignoring case). Creating and deleting a character are each one atomic batch over those
// records; deleting also removes every other module's part of the character. The stored text is the Rust build's.
//
// **Playing.** `account.play <character>` writes `CharacterEntered` (the spawn module places the body where the
// character was); `account.logout` writes `CharacterLeft` and returns to the list. A disconnect ends the session (the
// spawn module saves the place itself, from `NetClientLeft`); a takeover (`NetClientRejoined` in the same tick) moves
// the session, still playing, to the new connection.
//
// **Screens** (this machine's player; pure `account_screen`): Login (name field), Joining, Characters (list, new-name
// field, Previous/Next/Play/Delete, Delete asks for a second press), Playing (nothing on screen from this module;
// Escape opens a pause menu with Resume and Log out). Sign out (`account.sign_out`, without a network only: a script
// can switch accounts) returns to Login. The list has one line per allowed character (`AccountConfig::max_characters`).
//
// Commands: account.login|world|create|play|logout|sign_out|delete|pick_next|pick_previous|play_picked|delete_picked|
// toggle_pause_menu|show_notice, assert.account_characters|account_playing|account_played|account_screen.
// Action `account_pause_menu` on Escape. Numbers: `AccountConfig`.
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::modules_account {

// Most characters an account may have in one world that a session can carry (its shared state must fit one network
// value).
inline constexpr std::size_t most_characters_per_world = 8;

// How many letters and digits a login or character name has (both ends included).
struct NameLength {
    std::size_t shortest = 3;
    std::size_t longest = 16;
    [[nodiscard]] bool operator==(const NameLength&) const = default;
};

// Insert before installing to change the defaults (the same on server and clients).
struct AccountConfig {
    // The world (server) characters made here belong to: lowercase letters, digits, `_`, `-`.
    std::string world = "dev";
    // Most characters of one account in this world (placeholder number).
    std::size_t max_characters = 5;
    // How long a login or character name is (placeholder numbers).
    NameLength name_length;

    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, std::string> validate() const;
    [[nodiscard]] bool operator==(const AccountConfig&) const = default;
};

// One character as a session lists it.
struct CharacterSummary {
    gameplay_api::CharacterId id;
    std::string name;

    static void net_fields(auto& self, auto&& field) {
        field("id", self.id);
        field("name", self.name);
    }
    [[nodiscard]] bool operator==(const CharacterSummary&) const = default;
};

// A logged-in player (shared state on the entity `session_entity_name`).
struct AccountSession {
    gameplay_api::PlayerId player;
    gameplay_api::AccountId account;
    // The world (server) the characters belong to.
    std::string world;
    // The account's characters in this world, in the order they were made.
    std::vector<CharacterSummary> characters;
    // The character being played, if any.
    std::optional<gameplay_api::CharacterId> playing;
    // The last thing the player should read (why a request was refused); empty: nothing.
    std::string notice;

    static constexpr engine_api::NetStateInfo net{.id = "account.session"};
    static void net_fields(auto& self, auto&& field) {
        field("player", self.player);
        field("account", self.account);
        field("world", self.world);
        field("characters", self.characters);
        field("playing", self.playing);
        field("notice", self.notice);
    }
    [[nodiscard]] bool operator==(const AccountSession&) const = default;

    // The listed character with this id.
    [[nodiscard]] const CharacterSummary* character(const gameplay_api::CharacterId& id) const;
    // The listed character with this name (ignoring ASCII case).
    [[nodiscard]] const CharacterSummary* character_named(std::string_view name) const;
};

// The entity name of a player's session: `account/<player id>`.
[[nodiscard]] std::string session_entity_name(gameplay_api::PlayerId player);

// Why `name` cannot be a login or character name, or nothing when it can: only letters A-Z and digits (so it is also a
// record name once lowercased), within `length`, starting with a letter.
[[nodiscard]] std::optional<std::string> name_problem(std::string_view name, const NameLength& length);
// The account of a login name: the name in lowercase (`Alice` and `alice` are one account).
[[nodiscard]] gameplay_api::AccountId account_id_for_login(std::string_view name);

// The player id of an account's connection: `dev:<account>`.
[[nodiscard]] std::string player_id_for_account(const gameplay_api::AccountId& account);
// The account of a player id made by `DevNameLogin`.
[[nodiscard]] std::optional<gameplay_api::AccountId> account_of_player_id(std::string_view player_id);

// Lets a client in when its token is a valid login name, as player id `dev:<account>`. No password: a development
// login until platform accounts exist (their check replaces this one).
class DevNameLogin final : public engine_api::NetIdentityCheck {
public:
    explicit DevNameLogin(NameLength name_length) : name_length_(name_length) {}
    [[nodiscard]] engine_api::NetIdentityDecision check(const engine_api::NetIdentityRequest& request) override;

private:
    NameLength name_length_;
};

// Which screen this machine's player sees.
enum class AccountScreen : std::uint8_t {
    // Type a name and log in.
    Login,
    // The login name went to the server; waiting for the session.
    Joining,
    // The character list.
    Characters,
    // Playing a character.
    Playing
};

// The screen for this machine's `session` (none before the server opened it) when a login name was or was not sent
// yet. Pure.
[[nodiscard]] AccountScreen account_screen(const AccountSession* session, bool login_sent);

// Adds accounts, characters, their screens and the `account.*` commands. Insert an `AccountConfig` first to change the
// world name or the limits.
void install_account(engine_api::App& app);

}  // namespace retreat::modules_account
