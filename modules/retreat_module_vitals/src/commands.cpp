// `vitals.set` and `assert.vitals` (port of lib.rs).
#include <algorithm>
#include <cstdint>
#include <expected>
#include <format>
#include <string>

#include "retreat_combat_kit/who.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "systems.hpp"

namespace retreat::modules_vitals {

namespace {

using engine_api::CommandArgs;
using engine_api::CommandError;
using engine_api::CommandOutcome;
using engine_api::CommandResult;
using gameplay_api::Vitals;

[[nodiscard]] std::expected<engine_api::Entity, CommandError> vitals_of(engine_api::World& world,
                                                                        const CommandArgs& args) {
    const auto name = args.parse<std::string>(0, "entity");
    if (!name) {
        return std::unexpected(name.error());
    }
    const auto entity = combat_kit::named(world, *name);
    if (!entity) {
        return std::unexpected(args.failure(std::format("there is no entity `{}`", *name)));
    }
    if (!world.has<Vitals>(*entity)) {
        return std::unexpected(args.failure(std::format("`{}` has no stamina or mana", *name)));
    }
    return *entity;
}

}  // namespace

// `vitals.set <entity> <stamina> <mana>`: whole points, kept within the maximums.
CommandResult set_command(engine_api::World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(3); !count) {
        return std::unexpected(count.error());
    }
    const auto stamina = args.parse<std::uint32_t>(1, "stamina");
    if (!stamina) {
        return std::unexpected(stamina.error());
    }
    const auto mana = args.parse<std::uint32_t>(2, "mana");
    if (!mana) {
        return std::unexpected(mana.error());
    }
    const auto entity = vitals_of(world, args);
    if (!entity) {
        return std::unexpected(entity.error());
    }
    Vitals& vitals = world.get<Vitals>(*entity);
    vitals.stamina_milli = std::min(*stamina, vitals.stamina_max) * gameplay_api::milli;
    vitals.mana_milli = std::min(*mana, vitals.mana_max) * gameplay_api::milli;
    return CommandOutcome::proceed();
}

// `assert.vitals <entity> <stamina> <mana>`.
CommandResult assert_command(engine_api::World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(3); !count) {
        return std::unexpected(count.error());
    }
    const auto stamina = args.parse<std::uint32_t>(1, "stamina");
    if (!stamina) {
        return std::unexpected(stamina.error());
    }
    const auto mana = args.parse<std::uint32_t>(2, "mana");
    if (!mana) {
        return std::unexpected(mana.error());
    }
    const auto entity = vitals_of(world, args);
    if (!entity) {
        return std::unexpected(entity.error());
    }
    const Vitals& vitals = world.get<Vitals>(*entity);
    if (vitals.stamina() != *stamina || vitals.mana() != *mana) {
        return std::unexpected(args.failure(std::format("it has {} stamina and {} mana, expected {} and {}",
                                                        vitals.stamina(), vitals.mana(), *stamina, *mana)));
    }
    return CommandOutcome::proceed();
}

}  // namespace retreat::modules_vitals
