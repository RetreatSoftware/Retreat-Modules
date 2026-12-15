# Damage, death, spawn protection and respawn (CLAUDE.md "C++ modules").
retreat_add_library(retreat_module_health
    src/commands.cpp src/damage.cpp src/module.cpp src/respawn.cpp src/sounds.cpp)
target_link_libraries(retreat_module_health PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_health
        tests/damage_test.cpp tests/respawn_test.cpp tests/sounds_test.cpp tests/network_test.cpp)
    target_link_libraries(retreat_module_health_test PRIVATE retreat_engine_netcore)
endif()
