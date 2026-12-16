# What every crawler combat module does the same way (a library, not a module: it registers nothing, owns no state).
retreat_add_library(retreat_combat_kit
    src/aim.cpp src/flight.cpp src/press.cpp src/readout.cpp src/strike.cpp src/who.cpp)
target_link_libraries(retreat_combat_kit PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_combat_kit tests/press_test.cpp tests/golden_test.cpp)
    retreat_golden_test(retreat_combat_kit_test combat.json)
endif()
