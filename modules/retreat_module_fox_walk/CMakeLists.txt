# The fox_walk module (port of crates/retreat_module_fox_walk).
retreat_add_library(retreat_module_fox_walk src/module.cpp)
target_link_libraries(retreat_module_fox_walk PUBLIC retreat_engine_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_fox_walk tests/fox_walk_test.cpp)
endif()
