# Entering dungeons through city portals and gates, the fixed entrances, arrival protection (CLAUDE.md "C++ modules").
retreat_add_library(retreat_module_entry_portals
    src/channel.cpp src/commands.cpp src/entrance.cpp src/looks.cpp src/module.cpp src/portal_place.cpp
    src/sounds.cpp)
target_link_libraries(retreat_module_entry_portals PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_entry_portals
        tests/network_test.cpp tests/portal_test.cpp)
    target_link_libraries(retreat_module_entry_portals_test PRIVATE retreat_engine_netcore)
endif()
