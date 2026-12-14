#include "retreat_weapon_kit/commands.hpp"

#include <format>

#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_weapon_kit/player.hpp"

namespace retreat::weapon_kit {

engine_api::CommandResult reload_weapon(engine_api::World& world, const engine_api::CommandArgs& args,
                                        gameplay_api::WeaponKind kind, WeaponTicks ticks) {
    if (const auto counted = args.expect_count(0); !counted) {
        return std::unexpected(counted.error());
    }
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto character = gameplay_api::character_of(world, *player);
    if (!character) {
        return gameplay_api::refused(world, args, "the player has no character");
    }
    if (!may_fight(world, *character)) {
        return gameplay_api::refused(world, args, "the player is dead or the match is over");
    }
    const auto* inventory = world.try_get<const gameplay_api::Inventory>(*character);
    const auto& catalog = world.resource<gameplay_api::ItemCatalog>();
    if (!gameplay_api::owns_weapon(inventory, catalog, kind)) {
        return gameplay_api::refused(world, args, "the player does not carry this weapon");
    }
    const auto reserve = gameplay_api::reserve_of(inventory, catalog, kind);
    auto* weapons = world.try_get<gameplay_api::Weapons>(*character);
    if (weapons == nullptr) {
        return gameplay_api::refused(world, args, "the player has no weapon yet");
    }
    const gameplay_api::WeaponStatus* current = weapons->of(kind);
    if (current == nullptr) {
        return gameplay_api::refused(world, args, "the player does not have this weapon yet");
    }
    gameplay_api::WeaponStatus next = *current;
    if (!try_reload(next, ticks, reserve)) {
        return gameplay_api::refused(world, args, "the magazine is full, already reloading, or the reserve is empty");
    }
    weapons->put(next);
    return engine_api::CommandOutcome::proceed();
}

engine_api::CommandResult assert_weapon(engine_api::World& world, const engine_api::CommandArgs& args,
                                        gameplay_api::WeaponKind kind, std::string_view what,
                                        std::uint32_t (*read)(const gameplay_api::WeaponStatus&)) {
    if (const auto counted = args.expect_count(2); !counted) {
        return std::unexpected(counted.error());
    }
    const auto id = args.parse<std::uint32_t>(0, "player");
    if (!id) {
        return std::unexpected(id.error());
    }
    const auto expected = args.parse<std::uint32_t>(1, what);
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto character = gameplay_api::character_of(world, gameplay_api::PlayerId{.value = *id});
    const gameplay_api::Weapons* weapons = character ? world.try_get<const gameplay_api::Weapons>(*character) : nullptr;
    const gameplay_api::WeaponStatus* weapon = weapons != nullptr ? weapons->of(kind) : nullptr;
    if (weapon == nullptr) {
        return std::unexpected(
            args.failure(std::format("player {} has no {} weapon", *id, gameplay_api::weapon_label(kind))));
    }
    const std::uint32_t actual = read(*weapon);
    if (actual != *expected) {
        return std::unexpected(
            args.failure(std::format("player {} has {} {}, expected {}", *id, actual, what, *expected)));
    }
    return engine_api::CommandOutcome::proceed();
}

}  // namespace retreat::weapon_kit
