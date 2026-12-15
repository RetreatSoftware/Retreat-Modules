# The orbit_camera module (port of crates/retreat_module_orbit_camera).
retreat_add_library(retreat_module_orbit_camera src/module.cpp)
target_link_libraries(retreat_module_orbit_camera PUBLIC retreat_engine_api retreat_coresdk_math)
if(RETREAT_MODULES_BUILD_TESTS)
    retreat_add_test(retreat_module_orbit_camera tests/orbit_camera_test.cpp)
endif()
