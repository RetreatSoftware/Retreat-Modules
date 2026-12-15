# Inventory (port of crates/retreat_module_inventory).
retreat_add_library(retreat_module_inventory
    src/commands.cpp src/config.cpp src/input.cpp src/module.cpp src/sounds.cpp src/systems.cpp)
target_link_libraries(retreat_module_inventory PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_inventory tests/inventory_test.cpp)
endif()
