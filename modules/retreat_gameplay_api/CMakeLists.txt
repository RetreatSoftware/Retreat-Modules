# The gameplay contract: what gameplay modules share (CLAUDE.md "C++ modules").
retreat_add_library(retreat_gameplay_api
    src/acting.cpp src/area.cpp src/attack_timing.cpp src/combat.cpp src/container.cpp src/contract.cpp
    src/economy.cpp src/expedition.cpp src/gate.cpp src/grid_item.cpp src/health.cpp src/interaction.cpp
    src/item.cpp src/item_roll.cpp src/item_world.cpp src/kill_log.cpp src/look.cpp src/loot.cpp src/player.cpp
    src/progression.cpp src/roster.cpp src/score.cpp src/shown_actions.cpp src/sound.cpp src/spawn_choice.cpp
    src/stats.cpp src/time.cpp src/wallet.cpp src/weapon.cpp)
target_link_libraries(retreat_gameplay_api PUBLIC retreat_engine_api retreat_engine_store)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_gameplay_api
        tests/attack_timing_test.cpp tests/combat_test.cpp tests/container_test.cpp tests/contract_test.cpp
        tests/economy_test.cpp tests/expedition_test.cpp tests/gate_test.cpp tests/grid_item_test.cpp
        tests/interaction_test.cpp tests/item_roll_test.cpp tests/item_world_test.cpp tests/loot_test.cpp
        tests/progression_test.cpp tests/rules_test.cpp tests/shown_actions_test.cpp
        tests/shown_equipment_test.cpp tests/stats_test.cpp tests/time_test.cpp tests/golden_test.cpp)
    retreat_golden_test(retreat_gameplay_api_test combat.json timing.json)
endif()
