# PvP rules: the kill reveal (CLAUDE.md "C++ modules").
retreat_add_library(retreat_module_pvp_rules src/module.cpp)
target_link_libraries(retreat_module_pvp_rules PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_pvp_rules tests/pvp_rules_test.cpp tests/network_test.cpp)
    target_link_libraries(retreat_module_pvp_rules_test PRIVATE retreat_engine_netcore)
endif()
