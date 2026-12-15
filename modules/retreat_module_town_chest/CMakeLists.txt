# Town chest: every account's unlimited safe storage (port of crates/retreat_module_town_chest).
retreat_add_library(retreat_module_town_chest src/module.cpp)
target_link_libraries(retreat_module_town_chest PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_town_chest tests/town_chest_test.cpp)
endif()
