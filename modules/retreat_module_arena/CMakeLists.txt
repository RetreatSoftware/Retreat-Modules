# The arena module (port of crates/retreat_module_arena).
retreat_add_library(retreat_module_arena src/module.cpp src/map.cpp src/graybox_map.cpp src/floor.cpp)
target_link_libraries(retreat_module_arena PUBLIC retreat_gameplay_api retreat_engine_api retreat_coresdk_math
                                                  retreat_engine_assets)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_arena tests/arena_test.cpp tests/map_test.cpp)
endif()
