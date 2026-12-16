# The match_rewards module (port of crates/retreat_module_match_rewards).
retreat_add_library(retreat_module_match_rewards src/module.cpp)
target_link_libraries(retreat_module_match_rewards PUBLIC retreat_gameplay_api retreat_engine_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_match_rewards tests/match_rewards_test.cpp tests/golden_test.cpp)
    retreat_golden_test(retreat_module_match_rewards_test arena_rules.json)
endif()
