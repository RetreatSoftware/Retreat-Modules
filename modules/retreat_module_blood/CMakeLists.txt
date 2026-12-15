# Blood: sprays of falling drops where hit points are lost (render only; CLAUDE.md "C++ modules").
retreat_add_library(retreat_module_blood src/module.cpp)
target_link_libraries(retreat_module_blood PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_blood tests/blood_test.cpp)
endif()
