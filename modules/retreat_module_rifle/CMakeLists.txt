# Hitscan rifle (port of crates/retreat_module_rifle).
retreat_add_library(retreat_module_rifle
    src/commands.cpp src/config.cpp src/input.cpp src/module.cpp src/state.cpp src/tracer.cpp)
target_link_libraries(retreat_module_rifle PUBLIC retreat_weapon_kit)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_rifle tests/rifle_test.cpp tests/rifle_net_test.cpp)
    target_link_libraries(retreat_module_rifle_test PRIVATE retreat_engine_netcore)
endif()
