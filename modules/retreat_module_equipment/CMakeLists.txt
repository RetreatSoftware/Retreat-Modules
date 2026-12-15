# Equipment: every playing character's worn items (port of crates/retreat_module_equipment).
retreat_add_library(retreat_module_equipment src/module.cpp)
target_link_libraries(retreat_module_equipment PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_equipment tests/equipment_test.cpp)
endif()
