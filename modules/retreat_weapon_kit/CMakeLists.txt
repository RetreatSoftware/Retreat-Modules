# What every weapon module does the same way (a library, not a module: it registers nothing and has no state).
retreat_add_library(retreat_weapon_kit
    src/commands.cpp src/inventory.cpp src/player.cpp src/rules.cpp src/sound.cpp src/trigger.cpp)
target_link_libraries(retreat_weapon_kit PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_weapon_kit
        tests/rules_test.cpp tests/inventory_test.cpp tests/trigger_test.cpp tests/golden_test.cpp)
    retreat_golden_test(retreat_weapon_kit_test arena_rules.json combat.json)
endif()
