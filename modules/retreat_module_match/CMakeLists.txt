# The match module: a timed free-for-all, decided by the server (port of crates/retreat_module_match).
retreat_add_library(retreat_module_match
    src/commands.cpp src/lifecycle.cpp src/module.cpp src/rules.cpp src/sounds.cpp)
target_link_libraries(retreat_module_match PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_match tests/match_test.cpp tests/golden_test.cpp)
    retreat_golden_test(retreat_module_match_test arena_rules.json)
endif()
