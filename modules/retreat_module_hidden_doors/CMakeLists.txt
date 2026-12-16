# Hidden doors: a fixed wall piece that rolls aside after a channel (port of crates/retreat_module_hidden_doors).
retreat_add_library(retreat_module_hidden_doors
    src/channel.cpp src/commands.cpp src/door.cpp src/looks.cpp src/module.cpp src/sounds.cpp)
target_link_libraries(retreat_module_hidden_doors PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_hidden_doors tests/door_test.cpp tests/network_test.cpp)
    target_link_libraries(retreat_module_hidden_doors_test PRIVATE retreat_engine_netcore)
endif()
