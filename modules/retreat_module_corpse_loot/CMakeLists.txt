# Corpse loot: a death leaves a corpse holding everything carried and worn (port of crates/retreat_module_corpse_loot).
retreat_add_library(retreat_module_corpse_loot src/module.cpp)
target_link_libraries(retreat_module_corpse_loot PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_corpse_loot tests/corpse_loot_test.cpp)
endif()
