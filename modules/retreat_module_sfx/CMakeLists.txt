# The sfx module (port of crates/retreat_module_sfx).
retreat_add_library(retreat_module_sfx src/module.cpp)
target_link_libraries(retreat_module_sfx PUBLIC retreat_engine_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_sfx tests/sfx_test.cpp)
endif()
