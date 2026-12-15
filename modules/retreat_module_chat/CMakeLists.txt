# Chat: world, local, party and whisper channels (port of crates/retreat_module_chat).
retreat_add_library(retreat_module_chat src/deliver.cpp src/module.cpp src/rules.cpp src/sounds.cpp)
target_link_libraries(retreat_module_chat PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_chat tests/chat_test.cpp tests/network_test.cpp)
    target_link_libraries(retreat_module_chat_test PRIVATE retreat_engine_netcore)
endif()
