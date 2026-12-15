# Dead players go back to the city and are revived (CLAUDE.md "C++ modules").
retreat_add_library(retreat_module_death_return src/module.cpp)
target_link_libraries(retreat_module_death_return PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_death_return tests/death_return_test.cpp)
endif()
