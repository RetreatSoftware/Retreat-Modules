// `door.open_now`, `door.close_now` and the assertions.
#include <format>
#include <string>

#include "internal.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_gameplay_api/acting.hpp"

namespace retreat::modules_hidden_doors {

namespace {

namespace api = engine_api;

// The configured door named by argument 0, or an error listing the known doors.
std::expected<std::string, api::CommandError> configured_door(api::World& world, const api::CommandArgs& args) {
    auto door = args.parse<std::string>(0, "door");
    if (!door) {
        return std::unexpected(door.error());
    }
    const auto& config = world.resource<HiddenDoorsConfig>();
    if (config.door(*door) != nullptr) {
        return door;
    }
    std::string known;
    for (const auto& configured : config.doors) {
        known += (known.empty() ? "" : ", ") + configured.piece;
    }
    return std::unexpected(
        args.failure(std::format("no hidden door `{}`; doors (map piece names in HiddenDoorsConfig::doors): {}", *door,
                                 known.empty() ? std::string("none") : known)));
}

// This machine's door entity of `door` and its state, or an error saying why there is none.
std::expected<std::pair<api::Entity, HiddenDoorState>, api::CommandError> door_here(api::World& world,
                                                                                    const api::CommandArgs& args,
                                                                                    const std::string& door) {
    auto doors = doors_here(world);
    const auto found = doors.find(door);
    if (found == doors.end()) {
        return std::unexpected(args.failure(std::format(
            "there is no `{}` here: it appears once its map piece `{}` exists (is the map loaded? on a client: is the "
            "character in that area?)",
            door_entity_name(door), piece_entity_name(door))));
    }
    return found->second;
}

}  // namespace

// `door.open_now <door>`: opens it now (routed to the server; already open: nothing).
api::CommandResult open_now_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto door = configured_door(world, args);
    if (!door) {
        return std::unexpected(door.error());
    }
    if (!gameplay_api::route_request(world, "door.open_now " + *door)) {
        return api::CommandOutcome::proceed();
    }
    const auto here = door_here(world, args, *door);
    if (!here) {
        return std::unexpected(here.error());
    }
    open_door(world, here->first);
    return api::CommandOutcome::proceed();
}

// `door.close_now <door>`: closes it now (routed to the server; already closed: nothing).
api::CommandResult close_now_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto door = configured_door(world, args);
    if (!door) {
        return std::unexpected(door.error());
    }
    if (!gameplay_api::route_request(world, "door.close_now " + *door)) {
        return api::CommandOutcome::proceed();
    }
    const auto here = door_here(world, args, *door);
    if (!here) {
        return std::unexpected(here.error());
    }
    close_door(world, here->first);
    return api::CommandOutcome::proceed();
}

// `assert.door <door> <open|closed>`: this machine's shared state of the door.
api::CommandResult assert_door_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto door = configured_door(world, args);
    if (!door) {
        return std::unexpected(door.error());
    }
    const auto wanted = args.parse<std::string>(1, "open|closed");
    if (!wanted) {
        return std::unexpected(wanted.error());
    }
    if (*wanted != "open" && *wanted != "closed") {
        return std::unexpected(args.failure(std::format("expected `open` or `closed`, got `{}`", *wanted)));
    }
    const auto here = door_here(world, args, *door);
    if (!here) {
        return std::unexpected(here.error());
    }
    const bool want_open = *wanted == "open";
    if (here->second.open != want_open) {
        return std::unexpected(args.failure(
            std::format("door `{}` is {}, expected {}", *door, here->second.open ? "open" : "closed", *wanted)));
    }
    return api::CommandOutcome::proceed();
}

// `assert.door_rolled <door> <fraction>`: the roll has gone at least that far (0 to 1).
api::CommandResult assert_rolled_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto door = configured_door(world, args);
    if (!door) {
        return std::unexpected(door.error());
    }
    const auto at_least = args.parse<float>(1, "fraction");
    if (!at_least) {
        return std::unexpected(at_least.error());
    }
    if (!(*at_least >= 0.0F && *at_least <= 1.0F)) {
        return std::unexpected(args.failure("fraction goes from 0 to 1, got " + api::display_number(*at_least)));
    }
    const auto here = door_here(world, args, *door);
    if (!here) {
        return std::unexpected(here.error());
    }
    const float fraction = roll_fraction(world, here->second);
    if (fraction + 1.0e-4F < *at_least) {
        return std::unexpected(
            args.failure(std::format("door `{}` has rolled {:.3f} (open: {}), expected at least {}", *door, fraction,
                                     here->second.open, api::display_number(*at_least))));
    }
    return api::CommandOutcome::proceed();
}

}  // namespace retreat::modules_hidden_doors
