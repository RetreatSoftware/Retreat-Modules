# The area map of the HUD (CLAUDE.md "C++ modules").
retreat_add_library(retreat_module_minimap src/map.cpp src/module.cpp)
target_link_libraries(retreat_module_minimap PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_minimap tests/minimap_test.cpp)
endif()
