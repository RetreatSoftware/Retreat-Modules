# Experience, levels, classes and stats, saved with the character (port of crates/retreat_module_progression).
retreat_add_library(retreat_module_progression
    src/commands.cpp src/module.cpp src/sounds.cpp src/systems.cpp src/ui.cpp src/xp.cpp)
target_link_libraries(retreat_module_progression PUBLIC retreat_gameplay_api retreat_combat_kit)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_progression tests/progression_test.cpp tests/network_test.cpp)
    target_link_libraries(retreat_module_progression_test PRIVATE retreat_engine_netcore)
    target_sources(retreat_module_progression_test PRIVATE tests/golden_test.cpp)
    retreat_golden_test(retreat_module_progression_test progression.json)
endif()
