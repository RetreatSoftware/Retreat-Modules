// `gates.*` and the assertions.
#include <algorithm>
#include <string>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_gameplay_api/item_world.hpp"

namespace retreat::modules_gates {

namespace {

namespace api = engine_api;

[[nodiscard]] std::expected<void, api::CommandError> need_authority(api::World& world, const api::CommandArgs& args) {
    if (gameplay_api::is_authority(world)) {
        return {};
    }
    return std::unexpected(args.failure("only the machine that decides the game opens and closes gates"));
}

// The gates this machine sees.
std::vector<gameplay_api::EntryGate> seen_gates(api::World& world) {
    std::vector<gameplay_api::EntryGate> seen;
    for (const api::Entity entity : world.holders_of<gameplay_api::EntryGate>()) {
        if (!world.has<api::RetiredEntity>(entity) && !world.has<api::RemoveNetEntity>(entity)) {
            seen.push_back(world.get<gameplay_api::EntryGate>(entity));
        }
    }
    return seen;
}

[[nodiscard]] std::string joined(const std::vector<std::string>& words) {
    std::string text;
    for (const auto& word : words) {
        text += (text.empty() ? "" : ", ") + word;
    }
    return text;
}

}  // namespace

// `gates.open <dungeon> <spot> [shown rank]`: opens a gate now (shown at its true rank unless given).
api::CommandResult open_command(api::World& world, const api::CommandArgs& args) {
    if (args.count() < 2 || args.count() > 3) {
        return std::unexpected(args.failure("expected a dungeon, a spot and maybe a shown rank"));
    }
    if (const auto allowed = need_authority(world, args); !allowed) {
        return std::unexpected(allowed.error());
    }
    const auto dungeon = args.parse<std::string>(0, "dungeon");
    if (!dungeon) {
        return std::unexpected(dungeon.error());
    }
    const auto spot_name = args.parse<std::string>(1, "spot");
    if (!spot_name) {
        return std::unexpected(spot_name.error());
    }
    const GatesConfig config = world.resource<GatesConfig>();
    const GateSlot* slot = config.slot(*dungeon);
    if (slot == nullptr) {
        std::vector<std::string> known;
        known.reserve(config.slots.size());
        for (const auto& configured : config.slots) {
            known.push_back(configured.dungeon.value);
        }
        return std::unexpected(args.failure("no gate slot `" + *dungeon + "`; slots: " + joined(known)));
    }
    const GateSpot* spot = config.spot(*spot_name);
    if (spot == nullptr) {
        std::vector<std::string> known;
        known.reserve(config.spots.size());
        for (const auto& configured : config.spots) {
            known.push_back(configured.name);
        }
        return std::unexpected(args.failure("no gate spot `" + *spot_name + "`; spots: " + joined(known)));
    }
    gameplay_api::GateRank shown = slot->rank;
    if (args.count() == 3) {
        const auto text = args.parse<std::string>(2, "shown rank");
        if (!text) {
            return std::unexpected(text.error());
        }
        const auto rank = gameplay_api::parse_gate_rank(*text);
        if (!rank) {
            return std::unexpected(args.failure("`" + *text + "` is not a rank (E, D, C, B, A or S)"));
        }
        shown = *rank;
    }
    if (const auto opened = open_gate(world, *slot, *spot, shown); !opened) {
        return std::unexpected(args.failure(opened.error()));
    }
    return api::CommandOutcome::proceed();
}

// `gates.close <dungeon>`: closes the gate into that dungeon now, as if its time ran out.
api::CommandResult close_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    if (const auto allowed = need_authority(world, args); !allowed) {
        return std::unexpected(allowed.error());
    }
    const auto dungeon = args.parse<std::string>(0, "dungeon");
    if (!dungeon) {
        return std::unexpected(dungeon.error());
    }
    const auto open = open_gates(world);
    const auto found =
        std::ranges::find_if(open, [&](const OpenGate& gate) { return gate.life.dungeon.value == *dungeon; });
    if (found == open.end()) {
        return std::unexpected(args.failure("no gate into `" + *dungeon + "` is open"));
    }
    close_gate(world, found->entity, found->life.dungeon);
    return api::CommandOutcome::proceed();
}

// `gates.spawn_now`: one spawn check in this tick (the clock starts over).
api::CommandResult spawn_now_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    if (const auto allowed = need_authority(world, args); !allowed) {
        return std::unexpected(allowed.error());
    }
    world.resource<GateClock>().ticks = 0;
    spawn_one(world);
    return api::CommandOutcome::proceed();
}

// `assert.gates <count>`.
api::CommandResult assert_count_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::uint32_t>(0, "count");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto found = seen_gates(world).size();
    if (found != *expected) {
        return std::unexpected(
            args.failure(std::to_string(found) + " gates are seen, expected " + std::to_string(*expected)));
    }
    return api::CommandOutcome::proceed();
}

// `assert.gate <dungeon> <open|cleared|closed>` (open: open and not cleared).
api::CommandResult assert_gate_command(api::World& world, const api::CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto dungeon = args.parse<std::string>(0, "dungeon");
    if (!dungeon) {
        return std::unexpected(dungeon.error());
    }
    const auto expected = args.parse<std::string>(1, "state");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    std::string state = "closed";
    for (const auto& gate : seen_gates(world)) {
        if (gate.dungeon.value == *dungeon) {
            state = gate.cleared ? "cleared" : "open";
            break;
        }
    }
    if (*expected != "open" && *expected != "cleared" && *expected != "closed") {
        return std::unexpected(args.failure("`" + *expected + "` is not a gate state (open, cleared or closed)"));
    }
    if (state != *expected) {
        return std::unexpected(
            args.failure("the gate into `" + *dungeon + "` is " + state + ", expected " + *expected));
    }
    return api::CommandOutcome::proceed();
}

// `assert.gate_rank_text <text...|none>`: this machine's rank text (`none`: nothing shown).
api::CommandResult assert_rank_text_command(api::World& world, const api::CommandArgs& args) {
    const auto words = args.rest(0);
    if (words.empty()) {
        return std::unexpected(args.failure("expected the text, or `none`"));
    }
    std::string expected;
    for (const auto& word : words) {
        expected += (expected.empty() ? "" : " ") + word;
    }
    if (expected == "none") {
        expected.clear();
    }
    const auto* state = world.resource<api::UiHud>().widget(rank_widget);
    const std::string shown = state != nullptr && state->visible ? state->text : std::string();
    if (shown != expected) {
        return std::unexpected(args.failure("the gate rank text is `" + shown + "`, expected `" + expected + "`"));
    }
    return api::CommandOutcome::proceed();
}

}  // namespace retreat::modules_gates
