# The players module (port of crates/retreat_module_players).
retreat_add_library(retreat_module_players src/module.cpp)
target_link_libraries(retreat_module_players PUBLIC retreat_engine_api retreat_coresdk_math)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_players tests/players_test.cpp)
endif()
