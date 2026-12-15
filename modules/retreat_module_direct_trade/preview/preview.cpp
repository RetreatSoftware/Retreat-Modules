// The module preview of direct_trade: the demo character "Ada" and a second playing character "Bob" a metre away. A
// script cannot act for another player, so `preview.partner <join|accept|offer_gold|confirm>` does what Bob would do.
#include "retreat_preview/preview.hpp"

#include <cstdint>
#include <string>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_module_direct_trade/module.hpp"
#include "retreat_preview/demo_items.hpp"

namespace retreat::preview {

namespace {

constexpr std::uint32_t bob_player = 1;

gameplay_api::CharacterId bob() {
    return gameplay_api::CharacterId{.value = "bob-1"};
}

engine_api::CommandResult partner(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto what = args.parse<std::string>(0, "join|accept|offer_gold|confirm");
    if (!what) {
        return std::unexpected(what.error());
    }
    const gameplay_api::PlayerId player{.value = bob_player};
    if (*what == "join") {
        const auto body = world.spawn_named("character_bob-1_1");
        if (!body) {
            return std::unexpected(args.failure("Bob has already joined"));
        }
        world.add<gameplay_api::PlayerId>(*body, player);
        world.add<gameplay_api::PlayingCharacter>(
            *body, gameplay_api::PlayingCharacter{.id = bob(), .name = "Bob", .account = {.value = "bob"}});
        world.add<engine_api::Transform>(*body, engine_api::Transform{.translation = {1.0F, 0.0F, 0.0F}});
        return engine_api::CommandOutcome::proceed();
    }
    auto& book = world.resource<modules_direct_trade::TradeBook>();
    if (*what == "accept" || *what == "confirm") {
        const auto done = *what == "accept" ? book.accept(bob()) : book.confirm(bob());
        return done ? engine_api::CommandResult(engine_api::CommandOutcome::proceed())
                    : std::unexpected(args.failure(done.error()));
    }
    if (*what != "offer_gold") {
        return std::unexpected(args.failure("expected join, accept, offer_gold or confirm"));
    }
    const auto added = gameplay_api::add_to_container(
        world, player, gameplay_api::container_id(gameplay_api::ContainerKind::Bag, bob()),
        gameplay_api::NewItems{.unique = {}, .stack = gameplay_api::StackAmount{.base = "gold", .quantity = 80}}, {});
    if (!added || added->empty()) {
        return std::unexpected(args.failure("Bob's bag cannot take the gold yet"));
    }
    const auto moved = gameplay_api::move_item(
        world, player, added->front(), gameplay_api::container_id(gameplay_api::ContainerKind::TradeOffer, bob()), 0, 0,
        false);
    if (!moved) {
        return std::unexpected(args.failure(moved.error().message));
    }
    return engine_api::CommandOutcome::proceed();
}

}  // namespace

void preview_direct_trade(engine_api::App& app) {
    modules_direct_trade::install_direct_trade(app);
    demo_items::add_demo_character(app);
    engine_api::register_command(app, "preview.partner", "preview.partner <join|accept|offer_gold|confirm>", &partner);
}

}  // namespace retreat::preview
