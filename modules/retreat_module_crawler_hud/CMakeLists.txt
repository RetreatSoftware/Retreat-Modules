# The crawler's bars, ability line, channel bar and announcements (CLAUDE.md "C++ modules").
retreat_add_library(retreat_module_crawler_hud src/lines.cpp src/module.cpp src/show.cpp)
target_link_libraries(retreat_module_crawler_hud PUBLIC retreat_gameplay_api retreat_combat_kit)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_crawler_hud tests/crawler_hud_test.cpp)
endif()
