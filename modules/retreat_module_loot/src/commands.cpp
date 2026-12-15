// `assert.loot_*` (port of commands.rs).
#include <cstdint>
#include <expected>
#include <format>
#include <optional>
#include <string>

#include "internal.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_module_loot/state.hpp"

namespace retreat::modules_loot {

// `assert.loot_available <spot> <true|false>`.
engine_api::CommandResult assert_available_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto counted = args.expect_count(2); !counted) {
        return std::unexpected(counted.error());
    }
    const auto spot = args.parse<std::string>(0, "spot");
    if (!spot) {
        return std::unexpected(spot.error());
    }
    const auto expected = args.parse<bool>(1, "there");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    // A retired pickup may still hold the name of the one that replaced it.
    const std::string name = "pickup/" + *spot;
    std::optional<Pickup> pickup;
    world.for_each_named_in_name_order<const Pickup>([&](engine_api::Entity entity, const Pickup& found) {
        if (!world.has<engine_api::RetiredEntity>(entity) && world.name_of(entity) == name) {
            pickup = found;
        }
    });
    if (!pickup) {
        return std::unexpected(args.failure(std::format("there is no pickup at `{}`", *spot)));
    }
    if (pickup->is_there() != *expected) {
        return std::unexpected(args.failure(
            std::format("the pickup at `{}` is there: {}, expected {}", *spot, pickup->is_there(), *expected)));
    }
    return engine_api::CommandOutcome::proceed();
}

// `assert.loot_drops <count>`.
engine_api::CommandResult assert_drops_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto counted = args.expect_count(1); !counted) {
        return std::unexpected(counted.error());
    }
    const auto expected = args.parse<std::uint32_t>(0, "count");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    std::uint32_t drops = 0;
    world.for_each_named_in_name_order<const Pickup>([&](engine_api::Entity entity, const Pickup& pickup) {
        const bool gone =
            world.has<engine_api::RetiredEntity>(entity) || world.has<engine_api::RemoveNetEntity>(entity);
        drops += !gone && pickup.origin.kind == PickupOrigin::Kind::Drop ? 1U : 0U;
    });
    if (drops != *expected) {
        return std::unexpected(args.failure(std::format("{} drops lie around, expected {}", drops, *expected)));
    }
    return engine_api::CommandOutcome::proceed();
}

}  // namespace retreat::modules_loot
