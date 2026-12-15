// Town chest (crawler plan, phase 2): safe storage that is never lost, usable only in the city at a chest spot (the
// map's `ServiceSpots` of kind `town_chest`), with unlimited capacity (decided with the user): a grid of
// `TownChestConfig::columns` whose rows grow so there are always `TownChestConfig::spare_rows` empty rows below the
// lowest item (at least `TownChestConfig::min_rows`); a window shows `TownChestConfig::visible_rows` and scrolls.
//
// One chest per account, in every world (decided with the user 2026-11-28): every character of an account, in any
// world, uses the same chest. It is saved in this module's record part `town_chest` of `account/<id>` (no world in the
// key), on every change, in the contract's atomic item transaction. Every world server shares the records, so two
// characters of one account in two worlds may have the chest open at once: each transaction writes only if the chest's
// record is still what that server last saw (else nothing moves and the player is told to look again), and an open
// chest is read again every `TownChestConfig::refresh_seconds`, so each window shows what the other world did. In one
// world an account plays one character at a time; a chest that is already open for another character of the account
// there is not opened twice.
//
// Open while used. `chest.open` (a player request, in a safe area within reach of a chest spot) opens the contract
// container `chest/<character>` with the account's saved items, private to the player; it closes on `chest.close`,
// when the character walks out of reach or leaves the safe area, and when the character stops playing. While closed
// its items exist only in the record, so a big chest costs nothing. Items move in and out with the bag's and the
// chest's drops (`chest.put <uid> <x> <y> <0|1>`); the container is marked city-only, so no move touches it outside a
// safe area.
//
// A "Town chest" panel (Open / Close) shows while this machine's character stands at a chest spot. Assertions:
// `assert.chest_open`, `assert.chest_closed`, `assert.chest_items <count>`.
#pragma once

#include <cstdint>
#include <span>
#include <string_view>

#include "retreat_engine_api/app.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/container.hpp"

namespace retreat::modules_town_chest {

// This module's record part (and id): the contract's town chest record part.
inline constexpr std::string_view chest_record_part = "town_chest";
// The `ServiceSpots` kind of a chest spot.
inline constexpr std::string_view chest_spot_kind = "town_chest";
// The panel shown at a chest spot.
inline constexpr const char* panel_id = "town_chest";

// Chest numbers (placeholders; insert before installing to change).
struct TownChestConfig {
    std::uint32_t columns = 10;
    // The fewest rows, however empty.
    std::uint32_t min_rows = 8;
    // Empty rows kept below the lowest item (room to put more: the chest has no limit).
    std::uint32_t spare_rows = 2;
    // Rows a window shows at once.
    std::uint32_t visible_rows = 6;
    // How often an open chest is read again, so it shows what the account's characters in other worlds put in or
    // took out.
    float refresh_seconds = 0.5F;
};

// The rows a chest holding `items` has: the lowest item's bottom plus the spare rows, at least the minimum. Pure.
[[nodiscard]] std::uint32_t chest_rows(const TownChestConfig& config, std::span<const gameplay_api::PlacedItem> items);

// The chest container of `playing` with `rows` rows: the account's chest, shown for this character.
[[nodiscard]] gameplay_api::ItemContainer chest_container(const TownChestConfig& config,
                                                          const gameplay_api::PlayingCharacter& playing,
                                                          std::uint32_t rows);

// Adds the town chest and the `chest.*` commands.
void install_town_chest(engine_api::App& app);

}  // namespace retreat::modules_town_chest
