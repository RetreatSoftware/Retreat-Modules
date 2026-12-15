# The module preview app (`retreat_modules_preview`): the Engine Sandbox plus the modules a run selects. It is the app of
# the module verify scripts (`scripts/verify/cpp_module_*.cmds`) and of module network scenarios. A module takes part by
# adding `retreat_module_<id>/preview/preview.cpp`; this file finds it, so no shared line changes.
add_executable(retreat_modules_preview src/main.cpp)
retreat_engine_sandbox_app(retreat_modules_preview)
target_include_directories(retreat_modules_preview PRIVATE include)

file(GLOB preview_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../retreat_module_*/preview/preview.cpp")
list(SORT preview_sources)
set(RETREAT_PREVIEW_DECLARATIONS "")
set(RETREAT_PREVIEW_ENTRIES "")
foreach(source IN LISTS preview_sources)
    get_filename_component(preview_folder "${source}" DIRECTORY)
    get_filename_component(module_folder "${preview_folder}" DIRECTORY)
    get_filename_component(library "${module_folder}" NAME)
    string(REPLACE "retreat_module_" "" id "${library}")
    target_sources(retreat_modules_preview PRIVATE "${source}")
    target_link_libraries(retreat_modules_preview PRIVATE ${library})
    string(APPEND RETREAT_PREVIEW_DECLARATIONS "void preview_${id}(engine_api::App& app);\n")
    string(APPEND RETREAT_PREVIEW_ENTRIES "        {\"${id}\", &preview_${id}},\n")
endforeach()
configure_file(src/registry.cpp.in "${CMAKE_CURRENT_BINARY_DIR}/registry.cpp" @ONLY)
target_sources(retreat_modules_preview PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/registry.cpp")
