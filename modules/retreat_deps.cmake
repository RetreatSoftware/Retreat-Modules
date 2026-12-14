# The repositories this one builds against, pinned by commit: coresdk.pin (cpp.mjs reads it too) and engine.pin.
# Root CLAUDE.md "C++ rules"; this repository's CLAUDE.md "C++ modules".
#
# CoreSDK: cpp.mjs has already checked the pin out (or RETREAT_CORESDK_DIR) and names its `cpp/` folder in the
# environment, because triplets and toolchains are needed before CMake runs.
# Engine: checked out here, once per PC and commit, into C:/retreat-tools/engine/<12 hex> (RETREAT_ENGINE_CACHE moves
# it), so every checkout compiles it from one path (one sccache entry, short object paths). RETREAT_ENGINE_DIR (an
# engine checkout) overrides the pin during development; the check queue refuses it.
include_guard(GLOBAL)
include(FetchContent)

function(retreat_read_pin file url_variable commit_variable)
    file(STRINGS "${file}" lines)
    set(url "")
    set(commit "")
    foreach(line IN LISTS lines)
        if(line MATCHES "^url[ \t]+([^ \t]+)")
            set(url "${CMAKE_MATCH_1}")
        elseif(line MATCHES "^commit[ \t]+([0-9a-f]+)")
            set(commit "${CMAKE_MATCH_1}")
        endif()
    endforeach()
    string(LENGTH "${commit}" length)
    if(NOT url OR NOT length EQUAL 40)
        message(FATAL_ERROR "${file} needs the lines 'url <git url>' and 'commit <40 hex characters>'")
    endif()
    set(${url_variable} "${url}" PARENT_SCOPE)
    set(${commit_variable} "${commit}" PARENT_SCOPE)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${file}")
endfunction()

function(retreat_git folder)
    execute_process(COMMAND git ${ARGN} WORKING_DIRECTORY "${folder}" RESULT_VARIABLE result ERROR_VARIABLE error)
    if(NOT result EQUAL 0)
        file(REMOVE_RECURSE "${folder}")
        message(FATAL_ERROR "git ${ARGN} failed: ${error}")
    endif()
endfunction()

# Sets `source_variable` to the engine checkout of the pin.
function(retreat_engine_checkout url commit source_variable)
    if(DEFINED ENV{RETREAT_ENGINE_DIR})
        file(TO_CMAKE_PATH "$ENV{RETREAT_ENGINE_DIR}" override)
        if(DEFINED ENV{RETREAT_CHECKS_DIR})
            message(FATAL_ERROR "RETREAT_ENGINE_DIR is set (${override}) in a check queue run, which tests the pinned engine: unset it where the queue runner starts")
        endif()
        if(NOT EXISTS "${override}/engine/CMakeLists.txt")
            message(FATAL_ERROR "RETREAT_ENGINE_DIR ${override} has no engine/CMakeLists.txt: point it at a Retreat-Engine-3D checkout")
        endif()
        message(STATUS "Using the engine checkout ${override} (RETREAT_ENGINE_DIR) instead of engine.pin")
        set(${source_variable} "${override}" PARENT_SCOPE)
        return()
    endif()
    if(DEFINED ENV{RETREAT_ENGINE_CACHE})
        file(TO_CMAKE_PATH "$ENV{RETREAT_ENGINE_CACHE}" cache)
    else()
        set(cache "C:/retreat-tools/engine")
    endif()
    string(SUBSTRING "${commit}" 0 12 short)
    set(target "${cache}/${short}")
    if(NOT EXISTS "${target}/engine/CMakeLists.txt")
        # Fetched into a folder of its own and renamed, so two builds at once never share a half-made checkout.
        string(RANDOM LENGTH 8 unique)
        set(temporary "${cache}/.fetch-${unique}")
        message(STATUS "Fetching the engine ${short} from ${url}")
        file(MAKE_DIRECTORY "${temporary}")
        retreat_git("${temporary}" init --quiet)
        retreat_git("${temporary}" fetch --quiet --depth 1 "${url}" "${commit}")
        retreat_git("${temporary}" checkout --quiet FETCH_HEAD)
        file(RENAME "${temporary}" "${target}" RESULT renamed)
        if(NOT renamed STREQUAL "0")
            file(REMOVE_RECURSE "${temporary}")
            if(NOT EXISTS "${target}/engine/CMakeLists.txt")
                message(FATAL_ERROR "cannot place the engine checkout in ${target}: ${renamed}")
            endif()
        endif()
    endif()
    set(${source_variable} "${target}" PARENT_SCOPE)
endfunction()

retreat_read_pin("${CMAKE_CURRENT_LIST_DIR}/coresdk.pin" retreat_coresdk_url retreat_coresdk_commit)
retreat_read_pin("${CMAKE_CURRENT_LIST_DIR}/engine.pin" retreat_engine_url retreat_engine_commit)

# CoreSDK is declared first: the first declaration of a name wins, so the engine uses this one.
if(DEFINED ENV{RETREAT_CORESDK_CPP})
    get_filename_component(retreat_coresdk_source "$ENV{RETREAT_CORESDK_CPP}/.." ABSOLUTE)
    set(FETCHCONTENT_SOURCE_DIR_RETREAT_CORESDK "${retreat_coresdk_source}" CACHE PATH "" FORCE)
endif()
FetchContent_Declare(retreat_coresdk
    GIT_REPOSITORY "${retreat_coresdk_url}"
    GIT_TAG "${retreat_coresdk_commit}"
    SOURCE_SUBDIR cpp)
FetchContent_MakeAvailable(retreat_coresdk)

retreat_engine_checkout("${retreat_engine_url}" "${retreat_engine_commit}" retreat_engine_source)
# One CoreSDK for the whole build: its flags, overlay ports and tidy rules are what the engine was checked with.
retreat_read_pin("${retreat_engine_source}/engine/coresdk.pin" retreat_ignored_url retreat_engine_coresdk_commit)
if(NOT retreat_engine_coresdk_commit STREQUAL retreat_coresdk_commit AND NOT DEFINED ENV{RETREAT_CORESDK_DIR}
        AND NOT DEFINED ENV{RETREAT_ENGINE_DIR})
    message(FATAL_ERROR "coresdk.pin (${retreat_coresdk_commit}) differs from the pinned engine's (${retreat_engine_coresdk_commit}): set coresdk.pin to the engine's commit, or bump engine.pin")
endif()
set(FETCHCONTENT_SOURCE_DIR_RETREAT_ENGINE "${retreat_engine_source}" CACHE PATH "" FORCE)
# EXCLUDE_FROM_ALL: only the engine targets a library here links are built (the engine still configures all of
# its folders, so vcpkg.json lists all of the engine's dependencies).
FetchContent_Declare(retreat_engine
    GIT_REPOSITORY "${retreat_engine_url}"
    GIT_TAG "${retreat_engine_commit}"
    SOURCE_SUBDIR engine
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(retreat_engine)
