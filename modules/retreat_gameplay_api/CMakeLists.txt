# The gameplay contract: what gameplay modules share (CLAUDE.md "C++ modules").
retreat_add_library(retreat_gameplay_api
    src/time.cpp)
target_link_libraries(retreat_gameplay_api PUBLIC retreat_engine_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_gameplay_api
        tests/time_test.cpp)
endif()
