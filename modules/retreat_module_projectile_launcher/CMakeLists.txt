# Rocket launcher (port of crates/retreat_module_projectile_launcher).
retreat_add_library(retreat_module_projectile_launcher
    src/commands.cpp src/config.cpp src/flight.cpp src/input.cpp src/looks.cpp src/module.cpp src/state.cpp)
target_link_libraries(retreat_module_projectile_launcher PUBLIC retreat_weapon_kit)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_projectile_launcher tests/launcher_test.cpp
        tests/launcher_net_test.cpp tests/golden_test.cpp)
    retreat_golden_test(retreat_module_projectile_launcher_test combat.json)
    target_link_libraries(retreat_module_projectile_launcher_test PRIVATE retreat_engine_netcore)
endif()
