cmake_minimum_required(VERSION 3.25)
# The version is the C# game's this port matches (its Directory.Build.props
# <Version>), so a C++ build and a C# one of the same behaviour say the same.
project(SkyNetCpp VERSION 2.0.11 LANGUAGES C CXX)

# The C++ port of SkyNET, on the C++ RetroEng port, built together with the
# engine's sources (cmake/engine.cmake). How to build: docs/building.md. The
# Android packaging is in android/ (Gradle calls this file; see
# android/README.md).
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# MSVC Release builds carry a PDB, so a crash report (logs/crash.txt) names the
# functions; /OPT:REF and /OPT:ICF keep the exe as small as without it.
if(MSVC)
    add_compile_options($<$<CONFIG:Release>:/Zi>)
    add_link_options($<$<CONFIG:Release>:/DEBUG> $<$<CONFIG:Release>:/OPT:REF>
                     $<$<CONFIG:Release>:/OPT:ICF>)
endif()

option(SKYNET_BUILD_TESTS "Build the port's tests and the engine's" ON)
if(NOT ANDROID)
    enable_testing()
endif()
include(cmake/engine.cmake)
include(cmake/build_date.cmake)

# The app needs SDL3's own target for its executable. The engine finds SDL3 in
# its directory; an imported SDL3 target is not visible here, so find it again.
# SDL3_DIR is already cached when the engine found a built SDL3; the target of
# one the engine fetched is visible here.
if(NOT TARGET SDL3::SDL3)
    find_package(SDL3 CONFIG QUIET)
endif()

# A GUI-subsystem exe on Windows (as the C# WinExe): no console window opens at
# start; --help, --console-log and the tools attach to the caller's console
# (TextLogSink::attach_parent_console). main() stays the entry point.
function(skynet_gui_exe target)
    if(NOT WIN32)
        return()
    endif()
    set_target_properties(${target} PROPERTIES WIN32_EXECUTABLE ON)
    if(MSVC)
        target_link_options(${target} PRIVATE "/ENTRY:mainCRTStartup")
    endif()
endfunction()

# The exe's icon and version (cmake/exe.rc.in), as the C# port's ApplicationIcon
# and <Version>: Explorer shows the icon and SDL takes it for the windows. Only
# Windows builds compile it (MSVC rc, MinGW windres).
if(WIN32)
    enable_language(RC)
endif()
function(skynet_exe_resources target name icon)
    if(NOT WIN32)
        return()
    endif()
    set(SKYNET_RC_NAME "${name}")
    set(SKYNET_RC_ICON "${PROJECT_SOURCE_DIR}/assets/icons/${icon}")
    # MSVC's linker makes the exe's manifest; elsewhere it is a resource.
    set(manifest "${PROJECT_SOURCE_DIR}/cmake/utf8.manifest")
    set(SKYNET_RC_MANIFEST "1 24 \"${manifest}\"")
    if(MSVC)
        set(SKYNET_RC_MANIFEST "")
        target_sources(${target} PRIVATE "${manifest}")
    endif()
    set(rc "${CMAKE_CURRENT_BINARY_DIR}/${target}.rc")
    configure_file("${PROJECT_SOURCE_DIR}/cmake/exe.rc.in" "${rc}" @ONLY)
    target_sources(${target} PRIVATE "${rc}")
endfunction()

add_library(skynet_warnings INTERFACE)
if(MSVC)
    target_compile_options(skynet_warnings INTERFACE /W4 /permissive-)
else()
    target_compile_options(skynet_warnings INTERFACE -Wall -Wextra -Wpedantic)
endif()

# Recast/Detour (the improved robots' nav mesh: docs/PORTING.md, "Navigation").
# The C# port
# uses DotRecast, a C# translation of the same library. Only the sources are
# downloaded: the library's own CMake asks for a CMake older than 4 allows and
# would also configure its demo, so the two static libraries are made here, from
# its source folders.
if(NOT TARGET recast OR NOT TARGET detour)
    include(FetchContent)
    FetchContent_Declare(recastnavigation
        GIT_REPOSITORY https://github.com/recastnavigation/recastnavigation.git
        GIT_TAG 6dc1667f580357e8a2154c28b7867bea7e8ad3a7  # v1.6.0
        SOURCE_SUBDIR cmake/only-downloaded
        GIT_PROGRESS TRUE)
    FetchContent_MakeAvailable(recastnavigation)

    set(RECASTNAVIGATION "${recastnavigation_SOURCE_DIR}")
    file(GLOB RECAST_SOURCES "${RECASTNAVIGATION}/Recast/Source/*.cpp")
    add_library(recast STATIC ${RECAST_SOURCES})
    target_include_directories(recast PUBLIC
        "${RECASTNAVIGATION}/Recast/Include")

    file(GLOB DETOUR_SOURCES "${RECASTNAVIGATION}/Detour/Source/*.cpp")
    add_library(detour STATIC ${DETOUR_SOURCES})
    target_include_directories(detour PUBLIC
        "${RECASTNAVIGATION}/Detour/Include")
    target_link_libraries(detour PUBLIC recast)
endif()
# The bots' path filter overrides dtQueryFilter (DotRecast's IDtQueryFilter):
# Detour makes its methods virtual only with this, on every user of its headers.
target_compile_definitions(detour PUBLIC DT_VIRTUAL_QUERYFILTER=1)
if(NOT MSVC)
    # Not ours to fix.
    target_compile_options(recast PRIVATE -w)
    target_compile_options(detour PRIVATE -w)
endif()

find_package(Threads REQUIRED)
add_subdirectory(src)

if(SKYNET_BUILD_TESTS AND NOT ANDROID)
    add_subdirectory(tests)
endif()

include(cmake/package.cmake)
