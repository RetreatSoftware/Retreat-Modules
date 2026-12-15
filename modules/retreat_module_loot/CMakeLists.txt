# Loot on the ground (port of crates/retreat_module_loot).
retreat_add_library(retreat_module_loot
    src/commands.cpp src/config.cpp src/looks.cpp src/module.cpp src/sounds.cpp src/systems.cpp)
target_link_libraries(retreat_module_loot PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_loot tests/loot_test.cpp)
endif()
