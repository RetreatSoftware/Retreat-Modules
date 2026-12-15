# Abilities: data-defined casts from the contract's generic effects (CLAUDE.md "C++ modules").
retreat_add_library(retreat_module_abilities src/cast.cpp src/looks.cpp src/module.cpp src/state.cpp)
target_link_libraries(retreat_module_abilities PUBLIC retreat_gameplay_api retreat_combat_kit)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_abilities tests/abilities_test.cpp tests/network_test.cpp)
    target_link_libraries(retreat_module_abilities_test PRIVATE retreat_engine_netcore)
endif()
