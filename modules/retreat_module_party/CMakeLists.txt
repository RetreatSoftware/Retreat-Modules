# Party: invitations, leader, shared membership and minimap marks (port of crates/retreat_module_party).
retreat_add_library(retreat_module_party src/book.cpp src/commands.cpp src/module.cpp src/sync.cpp)
target_link_libraries(retreat_module_party PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_party tests/party_test.cpp tests/network_test.cpp)
    target_link_libraries(retreat_module_party_test PRIVATE retreat_engine_netcore)
endif()
