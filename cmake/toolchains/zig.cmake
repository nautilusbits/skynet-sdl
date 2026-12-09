# The compiler of every Windows and Linux build: Zig's clang, pinned in
# cmake/tools.lock and unpacked by `build`. macOS builds with Apple clang and
# takes only Ninja from here.

# ---- The tools ---------------------------------------------------------------
# <tools>/<name>-<version>-<host>, as cmake/build.cmake unpacks them.
set(_tools "$ENV{SKYNET_TOOLS_DIR}")
if(NOT _tools)
    set(_tools "${CMAKE_CURRENT_LIST_DIR}/../../out/tools")
endif()
get_filename_component(_tools "${_tools}" ABSOLUTE)

if(CMAKE_HOST_WIN32)
    set(_host windows-x86_64)
    set(_exe .exe)
elseif(CMAKE_HOST_APPLE)
    set(_host macos-universal)
    set(_exe "")
else()
    set(_host linux-x86_64)
    set(_exe "")
endif()

# The folder of a tool of the lock file.
function(_locked_tool out name)
    file(STRINGS "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../tools.lock" pin
        REGEX "^${name} ${_host} ")
    string(REPLACE " " ";" pin "${pin}")
    list(GET pin 2 version)
    set(dir "${_tools}/${name}-${version}-${_host}")
    if(NOT EXISTS "${dir}")
        message(FATAL_ERROR "${dir} is missing: run build once, it fetches the tools")
    endif()
    set(${out} "${dir}" PARENT_SCOPE)
endfunction()

_locked_tool(_ninja ninja)
set(CMAKE_MAKE_PROGRAM "${_ninja}/ninja${_exe}" CACHE FILEPATH "" FORCE)
if(CMAKE_HOST_APPLE)
    return()
endif()

# ---- The target --------------------------------------------------------------
# glibc 2.28 (Debian 10, RHEL 8): the oldest a Linux build runs on.
_locked_tool(_zig_dir zig)
set(SKYNET_ZIG "${_zig_dir}/zig${_exe}")
if(CMAKE_HOST_WIN32 AND NOT SKYNET_CROSS_LINUX)
    set(_target x86_64-windows-gnu)
else()
    set(_target x86_64-linux-gnu.2.28)
endif()
if(SKYNET_CROSS_LINUX)
    set(CMAKE_SYSTEM_NAME Linux)
    set(CMAKE_SYSTEM_PROCESSOR x86_64)
endif()

set(CMAKE_C_COMPILER "${SKYNET_ZIG}" cc)
set(CMAKE_CXX_COMPILER "${SKYNET_ZIG}" c++)
set(CMAKE_C_COMPILER_TARGET ${_target})
set(CMAKE_CXX_COMPILER_TARGET ${_target})
# Zig's other tools are arguments of the one exe: the rules are in
# zig-rules.cmake.
set(CMAKE_AR "${SKYNET_ZIG}" CACHE FILEPATH "" FORCE)
set(CMAKE_RANLIB "${SKYNET_ZIG}" CACHE FILEPATH "" FORCE)
set(CMAKE_RC_COMPILER "${SKYNET_ZIG}")
set(CMAKE_USER_MAKE_RULES_OVERRIDE "${CMAKE_CURRENT_LIST_DIR}/zig-rules.cmake")

# ---- The flags ---------------------------------------------------------------
# Zig maps every -O to its own modes and compiles those with -O2 (or -O0 and
# UBSan traps): -Xclang gives clang the asked level. CMake appends its own
# -g (Debug) and -O3 -DNDEBUG (Release).
get_filename_component(_source "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
foreach(lang C CXX)
    # No path of this machine in a program.
    set(CMAKE_${lang}_FLAGS_INIT
        "-fno-sanitize=undefined \"-ffile-prefix-map=${_source}=.\"")
    set(CMAKE_${lang}_FLAGS_DEBUG_INIT "-O1 -Xclang -O1 -UNDEBUG")
    # The function names and lines of a crash report's stack, no types.
    set(CMAKE_${lang}_FLAGS_RELEASE_INIT
        "-Xclang -O3 -gline-tables-only -ffunction-sections -fdata-sections")
endforeach()

# A Linux release exe ships without debug info or symbols (Zig drops both): they
# hold this machine's paths, and Zig's objcopy cannot split them off (0.17.1).
if(_target MATCHES "linux")
    set(CMAKE_EXE_LINKER_FLAGS_RELEASE_INIT
        "-Wl,--gc-sections -Wl,--strip-debug")
endif()
