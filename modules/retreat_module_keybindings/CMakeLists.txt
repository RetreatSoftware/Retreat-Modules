# The keybindings module (port of crates/retreat_module_keybindings).
retreat_add_library(retreat_module_keybindings src/module.cpp src/rules.cpp)
target_link_libraries(retreat_module_keybindings PUBLIC retreat_engine_api retreat_engine_store)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_keybindings tests/keybindings_test.cpp)
endif()
