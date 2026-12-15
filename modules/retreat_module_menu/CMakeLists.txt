# The menu module (port of crates/retreat_module_menu).
retreat_add_library(retreat_module_menu src/module.cpp)
target_link_libraries(retreat_module_menu PUBLIC retreat_engine_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_menu tests/menu_test.cpp)
endif()
