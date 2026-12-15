# Walking, sprinting, jumping and dashing for character bodies (module `character_movement`).
retreat_add_library(retreat_module_character_movement
    src/commands.cpp src/config.cpp src/module.cpp src/motion.cpp src/systems.cpp)
target_link_libraries(retreat_module_character_movement PUBLIC retreat_gameplay_api retreat_coresdk_math)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_character_movement
        tests/module_test.cpp tests/network_test.cpp tests/rule_test.cpp)
    target_link_libraries(retreat_module_character_movement_test PRIVATE retreat_engine_netcore)
endif()
