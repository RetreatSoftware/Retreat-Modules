# Crawler hit points: hits judged by area rules and guards, death without respawn, recovery, hit stun, sounds
# (port of crates/retreat_module_crawler_health).
retreat_add_library(retreat_module_crawler_health
    src/commands.cpp src/module.cpp src/readout.cpp src/recovery.cpp src/rules.cpp src/sounds.cpp)
target_link_libraries(retreat_module_crawler_health PUBLIC retreat_gameplay_api retreat_combat_kit)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_crawler_health tests/health_test.cpp tests/sounds_test.cpp tests/network_test.cpp)
    target_link_libraries(retreat_module_crawler_health_test PRIVATE retreat_engine_netcore)
endif()
