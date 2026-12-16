# World loot: opening the loot pile in reach and taking its items (port of crates/retreat_module_world_loot).
retreat_add_library(retreat_module_world_loot
    src/channel.cpp src/commands.cpp src/looks.cpp src/module.cpp src/sounds.cpp src/sync.cpp)
target_link_libraries(retreat_module_world_loot PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_world_loot tests/network_test.cpp tests/world_loot_test.cpp)
    target_link_libraries(retreat_module_world_loot_test PRIVATE retreat_engine_netcore)
endif()
