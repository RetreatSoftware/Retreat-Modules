# The spawner module (port of crates/retreat_module_spawner).
retreat_add_library(retreat_module_spawner src/module.cpp)
target_link_libraries(retreat_module_spawner PUBLIC retreat_engine_api retreat_coresdk_rng)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_spawner tests/spawner_test.cpp)
endif()
