// Accounts and characters (port of `account.rs`): who plays, and which saved character a body is.
//
// An account (a dev login by name until platform accounts exist) has several characters, each bound to a world. The
// `account` module owns accounts and the list of characters; when a player starts playing one it writes
// CharacterEntered, and the module that spawns bodies gives the body that character's PlayingCharacter and its saved
// place. Records of a character live under character_record_owner, one part per module.
#pragma once

#include <compare>
#include <string>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::gameplay_api {

// An account: its login name in lowercase (`alice`).
struct AccountId {
    std::string value;
    static void net_fields(auto& self, auto&& field) {
        field("value", self.value);
    }
    [[nodiscard]] auto operator<=>(const AccountId&) const = default;
};

// A character, unique on the server: `<account>-<number>` (`alice-1`). Lowercase letters, digits and `-`, so it is
// also a record owner segment.
struct CharacterId {
    std::string value;
    static void net_fields(auto& self, auto&& field) {
        field("value", self.value);
    }
    [[nodiscard]] auto operator<=>(const CharacterId&) const = default;
};

// The saved character a player's body is (on the body; shared state).
struct PlayingCharacter {
    CharacterId id;
    // The name players see (`Bob`).
    std::string name;
    AccountId account;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.playing_character"};
    static void net_fields(auto& self, auto&& field) {
        field("id", self.id);
        field("name", self.name);
        field("account", self.account);
    }
    [[nodiscard]] bool operator==(const PlayingCharacter&) const = default;
};

// A player starts playing a character (message, written where the game is decided): spawn its body at its saved place.
struct CharacterEntered {
    PlayerId player;
    PlayingCharacter character;
};

// A player stops playing a character but stays connected (message): save the character's place and remove its body.
struct CharacterLeft {
    PlayerId player;
    CharacterId character;
};

// The record owner of an account: `account/<id>`.
[[nodiscard]] inline std::string account_record_owner(const AccountId& account) {
    return "account/" + account.value;
}

// The record owner of a character: `character/<id>`. Deleting the character deletes every part.
[[nodiscard]] inline std::string character_record_owner(const CharacterId& character) {
    return "character/" + character.value;
}

}  // namespace retreat::gameplay_api
