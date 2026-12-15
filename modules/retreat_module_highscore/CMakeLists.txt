# The highscore module (port of crates/retreat_module_highscore).
retreat_add_library(retreat_module_highscore src/module.cpp)
target_link_libraries(retreat_module_highscore PUBLIC retreat_engine_api retreat_engine_store)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_highscore tests/highscore_test.cpp)
endif()
