// The account module's records (its part `account` of each owner) and the atomic changes to them. Public so the tests
// and `session` can use them; no other module does (a module never depends on another).
//
// - `account/<account>`: every character of the account in every world and the number the next one gets.
// - `character/<id>`: name, account and world of one character.
// - `world/<world>`: the character names taken in that world (lowercase), so a name is unique per world.
//
// Every world server shares the records, and one account may be logged in on two worlds at once, so the account record
// (and a world's names) may be changed by another server between reading and writing: each change writes only if they
// are still as read (`expect_unchanged`), and is decided again from fresh records when they were not, up to
// `conflict_attempts` times.
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <vector>

#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_module_account/module.hpp"

namespace retreat::modules_account {

// This module's part of every owner it writes.
inline constexpr const char* record_part = "account";
// The data version of every record of this module.
inline constexpr std::uint32_t record_version = 1;
// How often a change is decided again when another world server changed its records meanwhile.
inline constexpr std::size_t conflict_attempts = 4;

// Why one attempt at a change did not write.
struct AttemptFailure {
    // Another server changed a record in between: decide again.
    bool conflict = false;
    // Refused or failed (for the player), when not a conflict.
    std::string message;
};

// Runs `attempt` until it is not refused by a conflict (see the top of this file); the error is for the player.
template <class T, class Attempt>
[[nodiscard]] std::expected<T, std::string> decide_until_written(Attempt&& attempt) {
    for (std::size_t tries = 0; tries < conflict_attempts; ++tries) {
        std::expected<T, AttemptFailure> result = attempt();
        if (result) {
            return *std::move(result);
        }
        if (!result.error().conflict) {
            return std::unexpected(std::move(result.error().message));
        }
    }
    return std::unexpected("the account changed on another world " + std::to_string(conflict_attempts) +
                           " times meanwhile; try again");
}

// The account's characters in `world`, in the order they were made.
[[nodiscard]] std::expected<std::vector<CharacterSummary>, std::string> characters_in_world(
    const engine_store::RecordStore& store, const gameplay_api::AccountId& account, const std::string& world);

// Makes a character called `name` for `account` in the configured world: one atomic batch over the account, the
// character and the world's names. The error says why not (for the player).
[[nodiscard]] std::expected<CharacterSummary, std::string> create_character(engine_store::RecordStore& store,
                                                                            const AccountConfig& config,
                                                                            const gameplay_api::AccountId& account,
                                                                            std::string_view name);

// Deletes a character of `account` in the configured world: removes it from the account and the world's names and
// deletes every module's record of it, in one atomic batch.
[[nodiscard]] std::expected<void, std::string> delete_character(engine_store::RecordStore& store,
                                                                const AccountConfig& config,
                                                                const gameplay_api::AccountId& account,
                                                                const gameplay_api::CharacterId& character);

}  // namespace retreat::modules_account
