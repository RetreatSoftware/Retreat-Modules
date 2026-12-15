# Which area each character is in, interest zones, map pieces and art only where needed (CLAUDE.md "C++ modules").
retreat_add_library(retreat_module_areas
    src/art.cpp src/commands.cpp src/hud.cpp src/interest.cpp src/module.cpp src/zones.cpp)
target_link_libraries(retreat_module_areas PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_areas
        tests/areas_test.cpp tests/network_test.cpp tests/rules_test.cpp)
    target_link_libraries(retreat_module_areas_test PRIVATE retreat_engine_netcore)
endif()
