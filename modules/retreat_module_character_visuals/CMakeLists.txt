# How player characters look (render only; CLAUDE.md "C++ modules").
retreat_add_library(retreat_module_character_visuals
    src/animator.cpp src/commands.cpp src/config.cpp src/dress.cpp src/layered.cpp src/locomotion.cpp
    src/module.cpp src/outfit.cpp)
target_link_libraries(retreat_module_character_visuals PUBLIC retreat_gameplay_api)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_character_visuals
        tests/character_visuals_test.cpp tests/layered_test.cpp tests/outfit_test.cpp)
endif()
