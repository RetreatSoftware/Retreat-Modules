// The disconnect linger (crawler plan phase 4; decided with the user: a body whose player disconnects in a dungeon
// stays in the world for a while, vulnerable).
//
//  - A saved character's body that stops being played outside a safe area (its player disconnects, or logs out) is not
//    removed: it gets the contract's Lingering for PlayerSpawnConfig::linger_seconds and a player id no client has
//    (lingering_player_id), so its player may play another character meanwhile and no command of anyone moves it. Its
//    place is saved (a server crash during the linger keeps it where it was). In a safe area it leaves at once.
//  - Logging in during the linger takes the body back: when the character is played again (CharacterEntered), the
//    lingering body becomes the player's again where it stands.
//  - The linger ends with the body alive (decided with the user 2026-11-28): a safe extraction. Its place is saved as
//    the city's arrival point and the body leaves; everything it carries stays its own.
//  - Killed during the linger: the normal death rules; a lingering body that is in a safe area leaves at once, saved
//    there.
#include "retreat_module_player_spawn/linger.hpp"

#include <algorithm>
#include <format>
#include <string>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_player_spawn/config.hpp"

namespace retreat::modules_player_spawn {
namespace {

namespace api = engine_api;
using gameplay_api::Lingering;
using gameplay_api::PlayerId;
using gameplay_api::PlayingCharacter;

[[nodiscard]] bool body_lingers(api::World& world, api::Entity body) {
    return lingers_in(world.resource<const gameplay_api::MapAreas>(), world.try_get<const gameplay_api::InArea>(body));
}

void leave_now(api::World& world, api::Entity body) {
    world.add<api::RemovePhysicsBody>(body);
    world.remove<Lingering>(body);
}

}  // namespace

PlayerId lingering_player_id(std::uint64_t entry) {
    return PlayerId{.value = lingering_player_base | (static_cast<std::uint32_t>(entry) & ~lingering_player_base)};
}

bool lingers_in(const gameplay_api::MapAreas& areas, const gameplay_api::InArea* area) {
    if (areas.areas.empty() || area == nullptr) {
        return false;
    }
    const gameplay_api::Area* found = areas.get(area->area.value);
    return found != nullptr && !found->rules.safe;
}

void leave_or_linger(api::World& world, api::Entity body) {
    const float seconds = world.resource<const PlayerSpawnConfig>().linger_seconds;
    const bool lingers = seconds > 0.0F && body_lingers(world, body);
    save_place(world, body);
    if (!lingers) {
        world.add<api::RemovePhysicsBody>(body);
        return;
    }
    const api::DurationNs timestep = world.resource<const api::FixedTime>().timestep_ns();
    const std::uint64_t entry = ++world.resource<LingerCount>().count;
    world.add<Lingering>(body,
                         Lingering{.ticks_left = std::max(gameplay_api::ticks_from_seconds(seconds, timestep), 1U)});
    world.add<PlayerId>(body, lingering_player_id(entry));
}

std::optional<api::Entity> lingering_body(api::World& world, const gameplay_api::CharacterId& character) {
    std::optional<api::Entity> found;
    world.for_each_named_in_name_order<const PlayingCharacter, const Lingering>(
        [&](api::Entity entity, const PlayingCharacter& playing, const Lingering&) {
            if (!found && playing.id == character && !world.has<api::RetiredEntity>(entity) &&
                !world.has<api::RemovePhysicsBody>(entity)) {
                found = entity;
            }
        });
    return found;
}

void take_back(api::World& world, api::Entity body, PlayerId player) {
    world.add<PlayerId>(body, player);
    world.remove<Lingering>(body);
}

// Every tick where the game is decided: lingering bodies count down; in a safe area (sent home by death) a body leaves
// at once; at the end a living body is a safe extraction (saved at the city's arrival point) and leaves.
void count_down_lingering(api::World& world) {
    std::vector<api::Entity> bodies;
    world.for_each_named_in_name_order<const Lingering>([&](api::Entity entity, const Lingering&) {
        if (!world.has<api::RetiredEntity>(entity) && !world.has<api::RemovePhysicsBody>(entity)) {
            bodies.push_back(entity);
        }
    });
    for (const api::Entity body : bodies) {
        if (!body_lingers(world, body)) {
            save_place(world, body);
            leave_now(world, body);
            continue;
        }
        const std::uint32_t ticks_left = world.get<const Lingering>(body).ticks_left;
        if (ticks_left > 1) {
            world.add<Lingering>(body, Lingering{.ticks_left = ticks_left - 1});
            continue;
        }
        // Survived the linger: a safe extraction.
        if (const auto place = gameplay_api::city_arrival(world, body)) {
            save_place_at(world, body, *place);
        } else {
            save_place(world, body);
        }
        leave_now(world, body);
    }
}

// `assert.lingering <body> <yes|no>`: whether that body lingers (`no` also when it is gone).
api::CommandResult assert_lingering_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto name = args.parse<std::string>(0, "body");
    if (!name) {
        return std::unexpected(name.error());
    }
    const auto word = args.parse<std::string>(1, "yes or no");
    if (!word) {
        return std::unexpected(word.error());
    }
    if (*word != "yes" && *word != "no") {
        return std::unexpected(args.failure(std::format("say yes or no, not `{}`", *word)));
    }
    const bool wanted = *word == "yes";
    const auto body = gameplay_api::named_entity(world, *name);
    const bool lingering = body && !world.has<api::RemovePhysicsBody>(*body) && world.has<Lingering>(*body);
    if (lingering != wanted) {
        return std::unexpected(args.failure(std::format("`{}` {} lingering", *name, lingering ? "is" : "is not")));
    }
    return api::CommandOutcome::proceed();
}

}  // namespace retreat::modules_player_spawn
