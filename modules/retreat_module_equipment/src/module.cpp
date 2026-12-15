#include "retreat_module_equipment/module.hpp"

#include <algorithm>
#include <expected>
#include <format>
#include <map>
#include <string>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_gameplay_api/shown_actions.hpp"
#include "retreat_gameplay_api/shown_equipment.hpp"

namespace retreat::modules_equipment {

namespace {

using engine_api::CommandArgs;
using engine_api::CommandOutcome;
using engine_api::CommandResult;
using engine_api::World;
using namespace gameplay_api;

void keep_equipment(World& world) {
    keep_character_containers(world, ContainerKind::Equipment,
                              [](const PlayingCharacter& playing) { return equipment_container(playing.id); });
    sync_item_privacy(world);
}

// What each open equipment container holds: its items by slot index.
using WornBySlot = std::map<std::uint32_t, GridItem>;

std::map<std::string, WornBySlot> worn_by_container(World& world) {
    std::map<std::string, WornBySlot> worn;
    world.for_each_named_in_name_order<const GridItem, const ItemPlace>(
        [&](engine_api::Entity entity, const GridItem& item, const ItemPlace& place) {
            if (world.has<engine_api::RetiredEntity>(entity) || world.has<engine_api::RemoveNetEntity>(entity) ||
                !place.container.value.starts_with("equipment/")) {
                return;
            }
            worn[place.container.value].emplace(place.x, item);
        });
    return worn;
}

// Where the game is decided: every playing character's shown hands follow its equipment (ShownActions::main_hand and
// `shield`) and so does what it visibly wears (ShownEquipment: the base of every equipped item).
void show_hands(World& world) {
    if (!is_authority(world)) {
        return;
    }
    const std::map<std::string, WornBySlot> worn = worn_by_container(world);
    const GridItemCatalog& catalog = world.resource<GridItemCatalog>();
    const WornBySlot none;
    for (const PlayerCharacter& playing : playing_characters(world)) {
        const auto body = playing_body(world, playing.player);
        if (!body) {
            continue;
        }
        const auto found = worn.find(container_id(ContainerKind::Equipment, playing.character.id).value);
        const WornBySlot& slots = found == worn.end() ? none : found->second;
        std::optional<WeaponStyle> main_hand;
        if (const auto hand = slots.find(equip_slot_index(EquipSlot::MainHand)); hand != slots.end()) {
            const ItemBase* base = catalog.base(hand->second.base);
            if (base != nullptr && base->weapon) {
                main_hand = base->weapon->style;
            }
        }
        bool shield = false;
        if (const auto hand = slots.find(equip_slot_index(EquipSlot::OffHand)); hand != slots.end()) {
            const ItemBase* base = catalog.base(hand->second.base);
            shield = base != nullptr && base->shield;
        }
        change_shown_actions(world, body->entity, [&](ShownActions& shown) {
            shown.main_hand = main_hand;
            shown.shield = shield;
        });
        ShownEquipment shown_worn;
        for (const EquipSlot slot : equip_slots) {
            if (const auto item = slots.find(equip_slot_index(slot)); item != slots.end()) {
                shown_worn.worn.push_back(WornItem{.slot = slot, .base = item->second.base});
            }
        }
        const auto* current = world.try_get<const ShownEquipment>(body->entity);
        if (current == nullptr || !(*current == shown_worn)) {
            world.add<ShownEquipment>(body->entity, std::move(shown_worn));
        }
    }
}

// `equipment.put <uid> <slot index> <y> <0|1>`.
CommandResult put_command(World& world, const CommandArgs& args) {
    return put_request(world, args, "equipment.put", ContainerKind::Equipment);
}

// Sets the level of the actor's character (a test tool until progression exists).
template <class Level>
CommandResult set_level(World& world, const CommandArgs& args, Level level) {
    const auto player = actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto body = playing_body(world, *player);
    if (!body) {
        return refused(world, args, "you are not playing a character");
    }
    const std::uint32_t new_level = std::clamp<std::uint32_t>(level(character_level(world, body->entity)), 1, 100);
    world.add<CharacterLevel>(body->entity, CharacterLevel{.value = new_level});
    return CommandOutcome::proceed();
}

// `equipment.test_level <level>`.
CommandResult test_level_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto level = args.parse<std::uint32_t>(0, "level");
    if (!level) {
        return std::unexpected(level.error());
    }
    if (!route_request(world, std::format("equipment.test_level {}", *level))) {
        return CommandOutcome::proceed();
    }
    const std::uint32_t wanted = *level;
    return set_level(world, args, [wanted](std::uint32_t) { return wanted; });
}

// `equipment.test_level_up`.
CommandResult test_level_up_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    if (!route_request(world, "equipment.test_level_up")) {
        return CommandOutcome::proceed();
    }
    return set_level(world, args, [](std::uint32_t level) { return level + 1; });
}

// The slot's name as scripts write it: `main_hand`.
std::string slot_name(EquipSlot slot) {
    std::string name = lowercase_ascii(label(slot));
    std::ranges::replace(name, ' ', '_');
    return name;
}

// `assert.equipped <slot> <base|nothing>` for this machine's player.
CommandResult assert_equipped_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto name = args.parse<std::string>(0, "slot");
    const auto expected = args.parse<std::string>(1, "base");
    if (!name) {
        return std::unexpected(name.error());
    }
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto found = std::ranges::find_if(equip_slots, [&](EquipSlot slot) { return slot_name(slot) == *name; });
    if (found == equip_slots.end()) {
        return std::unexpected(args.failure(
            std::format("unknown slot `{}`; slots: head chest hands legs feet main_hand off_hand", *name)));
    }
    auto player = local_player_id(world.resource<engine_api::NetLocalClient>(), world.resource<SoloPlayer>());
    if (!player) {
        const auto sender = actor(world, args);
        if (!sender) {
            return std::unexpected(sender.error());
        }
        player = *sender;
    }
    const auto playing = playing_body(world, *player);
    if (!playing) {
        return std::unexpected(args.failure("this machine's player is not playing a character"));
    }
    std::string worn = "nothing";
    for (const PlacedItem& placed :
         container_items(world, container_id(ContainerKind::Equipment, playing->character.id))) {
        if (placed.place.x == equip_slot_index(*found)) {
            worn = placed.item.base;
            break;
        }
    }
    if (worn == *expected) {
        return CommandOutcome::proceed();
    }
    return std::unexpected(args.failure(std::format("the {} slot holds {}, expected {}", *name, worn, *expected)));
}

// Shows the test panel while this machine's player plays a character (and tests are on).
void show_test_panel_while_playing(World& world) {
    bool wanted = false;
    if (world.resource<EquipmentConfig>().test_commands) {
        const auto player = local_player_id(world.resource<engine_api::NetLocalClient>(), world.resource<SoloPlayer>());
        wanted = player.has_value() && playing_body(world, *player).has_value();
    }
    auto& panels = world.resource<engine_api::UiPanels>();
    if (panels.is_visible(test_panel_id) != wanted) {
        const auto set = panels.set_visible(test_panel_id, wanted);
        if (!set) {
            throw engine_api::FatalError(set.error());
        }
    }
}

}  // namespace

ItemContainer equipment_container(const CharacterId& character) {
    return ItemContainer{.id = container_id(ContainerKind::Equipment, character),
                         .kind = ContainerKind::Equipment,
                         .title = "Equipment",
                         .layout = ContainerLayout::equipment(),
                         .character = character,
                         .only_in_safe_area = false,
                         .drop_command = "equipment.put",
                         .record_owner = character_record_owner(character),
                         .record_part = std::string(equipment_record_part)};
}

void install_equipment(engine_api::App& app) {
    add_gameplay_contract(app);
    const EquipmentConfig config = app.world().init_resource<EquipmentConfig>();
    engine_api::register_command(app, "equipment.put", "equipment.put <uid> <slot index> <y> <0|1>", &put_command);
    engine_api::allow_client_command(app, "equipment.put");
    engine_api::register_command(app, "equipment.test_level", "equipment.test_level <level>", &test_level_command);
    engine_api::register_command(app, "equipment.test_level_up", "equipment.test_level_up", &test_level_up_command);
    engine_api::register_command(app, "assert.equipped", "assert.equipped <slot> <base|nothing>",
                                 &assert_equipped_command);
    engine_api::register_panel(
        app, {.id = test_panel_id,
              .title = "Level (test)",
              .anchor = engine_api::PanelAnchor::TopLeft,
              .direction = engine_api::PanelDirection::Column,
              .entries = {{.id = "level_up", .label = "Level up (test)", .command_line = "equipment.test_level_up"},
                          {.id = "level_reset", .label = "Back to level 1", .command_line = "equipment.test_level 1"}},
              .visible = false});
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("equipment.keep_equipment", &keep_equipment, {}, {},
                                           {std::string(gameplay_items_set)}));
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("equipment.show_hands", &show_hands, {"equipment.keep_equipment"}, {},
                                           {std::string(gameplay_items_set)}));
    app.add_system(engine_api::Schedule::Update,
                   engine_api::system_desc("equipment.show_test_panel", &show_test_panel_while_playing));
    if (config.test_commands) {
        engine_api::allow_client_command(app, "equipment.test_level");
        engine_api::allow_client_command(app, "equipment.test_level_up");
    }
}

}  // namespace retreat::modules_equipment
