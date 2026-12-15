# One character body per player at a spawn point (module `player_spawn`).
retreat_add_library(retreat_module_player_spawn
    src/characters.cpp src/commands.cpp src/linger.cpp src/module.cpp src/spawn.cpp)
target_link_libraries(retreat_module_player_spawn PUBLIC retreat_gameplay_api retreat_engine_store)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_player_spawn tests/spawn_test.cpp tests/linger_test.cpp)
endif()
