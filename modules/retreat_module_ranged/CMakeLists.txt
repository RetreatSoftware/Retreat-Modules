# Ranged: bows and staffs, predicted projectiles (CLAUDE.md "C++ modules").
retreat_add_library(retreat_module_ranged
    src/commands.cpp src/config.cpp src/input.cpp src/looks.cpp src/module.cpp src/sounds.cpp src/state.cpp)
target_link_libraries(retreat_module_ranged PUBLIC retreat_gameplay_api retreat_combat_kit)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_ranged tests/ranged_test.cpp tests/network_test.cpp)
    target_link_libraries(retreat_module_ranged_test PRIVATE retreat_engine_netcore)
endif()
