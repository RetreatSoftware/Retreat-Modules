cmake_minimum_required(VERSION 3.30...4.1)
project(retreat_modules LANGUAGES CXX)

# Off when a game fetches this repository, so it does not build the modules' tests.
option(RETREAT_MODULES_BUILD_TESTS "Build the modules' test executables" ${PROJECT_IS_TOP_LEVEL})
option(RETREAT_SANITIZE "Build with AddressSanitizer and UBSan (native only)" OFF)

include(retreat_deps.cmake)

if(RETREAT_MODULES_BUILD_TESTS)
    enable_testing()
    find_package(GTest CONFIG REQUIRED)
endif()

# A test that compares with `migration/reference/` (golden/reference_golden.hpp): `FILES` are the reference files it
# reads. A wasm test cannot read the repository, so there they are embedded in the executable.
get_filename_component(RETREAT_REFERENCE_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/../migration/reference" ABSOLUTE)
function(retreat_golden_test target)
    find_package(nlohmann_json CONFIG REQUIRED)
    target_link_libraries(${target} PRIVATE nlohmann_json::nlohmann_json)
    target_include_directories(${target} PRIVATE "${PROJECT_SOURCE_DIR}/golden")
    if(EMSCRIPTEN)
        foreach(file IN LISTS ARGN)
            target_link_options(${target} PRIVATE "SHELL:--embed-file ${RETREAT_REFERENCE_SOURCE}/${file}@/reference/${file}")
            set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${RETREAT_REFERENCE_SOURCE}/${file}")
        endforeach()
        target_compile_definitions(${target} PRIVATE RETREAT_REFERENCE_DIR="/reference")
    else()
        target_compile_definitions(${target} PRIVATE RETREAT_REFERENCE_DIR="${RETREAT_REFERENCE_SOURCE}")
    endif()
endfunction()

# Every library folder is one `retreat_<name>/` with its own CMakeLists.txt. Found by glob (not a list) so that
# module tasks running at once never edit the same line; targets link each other by name, so order is irrelevant.
file(GLOB retreat_library_lists CONFIGURE_DEPENDS LIST_DIRECTORIES false
    RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/retreat_*/CMakeLists.txt")
list(SORT retreat_library_lists)
foreach(library_list IN LISTS retreat_library_lists)
    get_filename_component(library_folder "${library_list}" DIRECTORY)
    add_subdirectory(${library_folder})
endforeach()
