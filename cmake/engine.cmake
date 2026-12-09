# The engine: a source checkout built in this project (the default), or an
# unpacked RetroEng SDK (SKYNET_RETROENG_SDK).
#
# retroeng.lock beside this file names the checkout's commit.

# SKYNET_RETROENG_SDK=<unpacked SDK>: the released engine, no engine build. Its
# package defines the same retroeng_* and imgui targets; its SDL3 is static,
# inside it. Only that folder is searched: the NDK's toolchain would re-root
# the path into its sysroot.
set(SKYNET_RETROENG_SDK "" CACHE PATH
    "An unpacked RetroEng SDK (empty: the source checkout)")
if(SKYNET_RETROENG_SDK)
    find_package(RetroEng 1.0 CONFIG REQUIRED
        PATHS "${SKYNET_RETROENG_SDK}/lib/cmake/RetroEng"
        NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
    message(STATUS
        "RetroEng ${RetroEng_VERSION}: the SDK in ${SKYNET_RETROENG_SDK}")
    return()
endif()

set(RETROENG_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/retroeng" CACHE PATH
    "The engine's source checkout")
if(NOT EXISTS "${RETROENG_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "No engine in ${RETROENG_DIR}: put an engine checkout in "
        "external/retroeng or pass -DRETROENG_DIR=<checkout>.")
endif()

# Another engine than the locked one builds, with a warning: the engine's own
# work is tried here too.
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/retroeng.lock" locked REGEX "^commit ")
string(REPLACE "commit " "" locked "${locked}")
execute_process(COMMAND git rev-parse HEAD
    WORKING_DIRECTORY "${RETROENG_DIR}"
    OUTPUT_VARIABLE engine_commit OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET RESULT_VARIABLE no_git)
if(NOT no_git AND NOT engine_commit STREQUAL locked)
    message(WARNING "RetroEng is at ${engine_commit}, the game is tested with "
        "${locked} (cmake/retroeng.lock)")
endif()

# ---- Shared dependencies -----------------------------------------------------
# The presets set SKYNET_DEPS_DIR: the fetched sources are there once for all
# of them. SDL3 is the engine's own (RETROENG_SDL3=fetch): static, with its
# patches (external/retroeng/cmake/sdl3), built in each build folder. Without
# SKYNET_DEPS_DIR (Android) the engine fetches everything in the build folder.
#
#   <deps>/src                    FetchContent's sources
#   <deps>/sdl3-<commit>/source   the engine's pinned SDL3, patched by it

# The SDL3 commit the engine pins.
function(skynet_sdl3_commit out)
    set(pins "${RETROENG_DIR}/cmake/RetroEngDependencies.cmake")
    file(READ "${pins}" text)
    if(NOT text MATCHES "set\\(RETROENG_SDL3_COMMIT ([0-9a-f]+)\\)")
        message(FATAL_ERROR "${pins} pins no SDL3 commit")
    endif()
    set(${out} "${CMAKE_MATCH_1}" PARENT_SCOPE)
endfunction()

function(skynet_run)
    execute_process(COMMAND ${ARGV} RESULT_VARIABLE result
        OUTPUT_VARIABLE output ERROR_VARIABLE output)
    if(NOT result EQUAL 0)
        list(JOIN ARGV " " line)
        message(FATAL_ERROR "${line}\n${output}")
    endif()
endfunction()

function(skynet_fetch_sdl3 source commit)
    if(EXISTS "${source}/CMakeLists.txt")
        return()
    endif()

    message(STATUS "SDL3: fetching ${commit}")
    find_package(Git REQUIRED)
    set(part "${source}.part")
    file(REMOVE_RECURSE "${part}")
    skynet_run("${GIT_EXECUTABLE}" init -q "${part}")
    skynet_run("${GIT_EXECUTABLE}" -C "${part}" fetch -q --depth 1
        https://github.com/libsdl-org/SDL.git ${commit})
    skynet_run("${GIT_EXECUTABLE}" -C "${part}" checkout -q ${commit})
    file(RENAME "${part}" "${source}")
endfunction()

# The Linux build's SDL3 configures against the sysroot: Zig's target sees
# nothing of the machine's own headers.
macro(skynet_sdl3_linux)
    include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/linux_sysroot.cmake")
    skynet_linux_sysroot(sysroot)
    set(host_exe "")
    if(CMAKE_HOST_WIN32)
        set(host_exe .exe)
        skynet_sysroot_env("${sysroot}")
    endif()
    # Some checks include a header without its folder.
    string(APPEND CMAKE_C_FLAGS " -idirafter ${sysroot}/usr/include")
    set(CMAKE_FIND_ROOT_PATH "${sysroot}")
    set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
    set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
    set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
    set(CMAKE_LIBRARY_ARCHITECTURE x86_64-linux-gnu)
    # Zig links a Linux PCH as an object and fails.
    set(CMAKE_DISABLE_PRECOMPILE_HEADERS ON)
    set(PKG_CONFIG_EXECUTABLE "${sysroot}/bin/pkgconf${host_exe}" CACHE
        FILEPATH "" FORCE)
    set(WAYLAND_SCANNER "${sysroot}/bin/wayland-scanner${host_exe}" CACHE
        FILEPATH "" FORCE)
endmacro()

if(SKYNET_DEPS_DIR AND NOT ANDROID)
    set(FETCHCONTENT_BASE_DIR "${SKYNET_DEPS_DIR}/src")
    skynet_sdl3_commit(sdl3_commit)
    string(SUBSTRING ${sdl3_commit} 0 12 sdl3_short)
    set(sdl3_source "${SKYNET_DEPS_DIR}/sdl3-${sdl3_short}/source")
    skynet_fetch_sdl3("${sdl3_source}" ${sdl3_commit})
    # Declared first, so the engine's FetchContent takes these folders: the
    # sources shared (the engine applies its patches once), the build not.
    include(FetchContent)
    FetchContent_Declare(SDL3 SOURCE_DIR "${sdl3_source}"
        BINARY_DIR "${CMAKE_CURRENT_BINARY_DIR}/_deps/sdl3-build")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND SKYNET_ZIG)
        skynet_sdl3_linux()
    endif()
endif()

# ---- The engine --------------------------------------------------------------
set(RETROENG_BUILD_TESTS ${SKYNET_BUILD_TESTS} CACHE BOOL "" FORCE)
add_subdirectory("${RETROENG_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/retroeng"
                 EXCLUDE_FROM_ALL)
