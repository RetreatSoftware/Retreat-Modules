# Crossfading music and ambience loops that follow the local player (CLAUDE.md "C++ modules").
retreat_add_library(retreat_module_music src/loops.cpp src/module.cpp src/mood.cpp)
target_link_libraries(retreat_module_music PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_music tests/music_test.cpp)
endif()
