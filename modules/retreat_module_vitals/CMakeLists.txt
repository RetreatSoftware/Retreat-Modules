# Stamina and mana pools: maximums from stats, regeneration, readout (port of crates/retreat_module_vitals).
retreat_add_library(retreat_module_vitals src/commands.cpp src/module.cpp src/regen.cpp src/systems.cpp)
target_link_libraries(retreat_module_vitals PUBLIC retreat_gameplay_api retreat_combat_kit)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_vitals tests/vitals_test.cpp)
    target_sources(retreat_module_vitals_test PRIVATE tests/golden_test.cpp)
    retreat_golden_test(retreat_module_vitals_test vitals.json)
endif()
