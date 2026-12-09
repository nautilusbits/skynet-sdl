# The build's driver (cmake -P), started by build.cmd and build.sh:
#
#   out/tools    the pinned tools (cmake/tools.lock); SKYNET_TOOLS_DIR moves them
#   out/zig      Zig's own cache (its libc++ and C runtime)
#   out/deps     SDL3 and the fetched sources, one copy for every preset
#   out/dev, out/release   the build folders (CMakePresets.json)
#   out/android  Gradle's
#   dist/        the packages

cmake_minimum_required(VERSION 3.25)
get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(OUT "${ROOT}/out")
file(TO_CMAKE_PATH "$ENV{SKYNET_TOOLS_DIR}" TOOLS)
# The toolchain file finds the tools by it.
set(ENV{SKYNET_TOOLS_DIR} "${TOOLS}")

# ---- The command line --------------------------------------------------------
set(ACTION "")
set(CONFIGURE_ARGS "")
set(past_dashes FALSE)
math(EXPR last_arg "${CMAKE_ARGC} - 1")
foreach(i RANGE ${last_arg})
    set(arg "${CMAKE_ARGV${i}}")
    if(NOT past_dashes)
        if(arg STREQUAL "--")
            set(past_dashes TRUE)
        endif()
        continue()
    endif()

    if(arg MATCHES "^-")
        list(APPEND CONFIGURE_ARGS "${arg}")
    elseif(NOT ACTION)
        set(ACTION "${arg}")
    else()
        message(FATAL_ERROR "One action at a time: ${ACTION}, ${arg}")
    endif()
endforeach()
# No action: the host's package.
if(NOT ACTION)
    set(ACTION dist-host)
endif()

# ---- Tools -------------------------------------------------------------------
# Runs a command and stops the build when it fails.
function(run)
    execute_process(COMMAND ${ARGV} WORKING_DIRECTORY "${ROOT}"
        RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
        list(JOIN ARGV " " line)
        message(FATAL_ERROR "Failed (${result}): ${line}")
    endif()
endfunction()

# Fetches a tool of the lock file: hashed before it is unpacked, into a folder
# of its own, then renamed.
function(fetch_tool name)
    file(STRINGS "${ROOT}/cmake/tools.lock" pin REGEX "^${name} ${HOST} ")
    if(NOT pin)
        message(FATAL_ERROR "cmake/tools.lock has no ${name} for ${HOST}")
    endif()
    string(REPLACE " " ";" pin "${pin}")
    list(GET pin 2 version)
    list(GET pin 3 sha256)
    list(GET pin 4 url)

    set(dir "${TOOLS}/${name}-${version}-${HOST}")
    if(EXISTS "${dir}")
        return()
    endif()

    message(STATUS "Fetching ${name} ${version}")
    string(RANDOM LENGTH 8 suffix)
    set(part "${dir}.part-${suffix}")
    foreach(attempt RANGE 1 3)
        file(DOWNLOAD "${url}" "${part}.archive" TLS_VERIFY ON STATUS status)
        list(GET status 0 code)
        if(code EQUAL 0)
            break()
        endif()
    endforeach()
    if(NOT code EQUAL 0)
        file(REMOVE "${part}.archive")
        message(FATAL_ERROR "${url}: ${status}")
    endif()
    file(SHA256 "${part}.archive" actual)
    if(NOT actual STREQUAL sha256)
        file(REMOVE "${part}.archive")
        message(FATAL_ERROR "Wrong SHA-256 of ${url}: ${actual}")
    endif()

    file(ARCHIVE_EXTRACT INPUT "${part}.archive" DESTINATION "${part}")
    # Zig's archive holds one folder; Ninja's holds the exe alone.
    file(GLOB top LIST_DIRECTORIES TRUE "${part}/*")
    if(IS_DIRECTORY "${top}")
        file(RENAME "${top}" "${dir}")
        file(REMOVE_RECURSE "${part}")
    else()
        file(RENAME "${part}" "${dir}")
    endif()
    file(REMOVE "${part}.archive")
endfunction()

function(fetch_tools)
    fetch_tool(ninja)
    if(NOT HOST MATCHES "^macos")
        fetch_tool(zig)
    endif()
endfunction()

# ---- Building ----------------------------------------------------------------
# Configures a preset and builds a build preset of it. A folder configured with
# the same arguments, tools and toolchain is left to Ninja, which configures
# again by itself when a CMake file changes.
function(build configure_preset build_preset)
    fetch_tools()
    set(dir "${OUT}/${configure_preset}")
    set(key "${CONFIGURE_ARGS};${TOOLS}")
    foreach(file CMakePresets.json cmake/tools.lock cmake/toolchains/zig.cmake
            cmake/toolchains/zig-rules.cmake cmake/toolchains/zig-linux.cmake)
        file(SHA256 "${ROOT}/${file}" hash)
        string(APPEND key ";${hash}")
    endforeach()
    set(stamp "${dir}/configured.txt")
    set(old_key "")
    if(EXISTS "${stamp}")
        file(READ "${stamp}" old_key)
    endif()
    if(NOT old_key STREQUAL key)
        run("${CMAKE_COMMAND}" --fresh --preset ${configure_preset} ${CONFIGURE_ARGS})
        file(WRITE "${stamp}" "${key}")
    endif()

    # Half the logical cores by default, so the machine stays usable while it
    # builds; SKYNET_JOBS=N overrides (e.g. all cores on a build server).
    cmake_host_system_information(RESULT cores QUERY NUMBER_OF_LOGICAL_CORES)
    math(EXPR jobs "${cores} / 2")
    if(jobs LESS 2)
        set(jobs 2)
    endif()
    if(DEFINED ENV{SKYNET_JOBS})
        set(jobs "$ENV{SKYNET_JOBS}")
    endif()
    run("${CMAKE_COMMAND}" --build --preset ${build_preset} --parallel ${jobs})
    # Zig keeps a copy of every object it compiles; Ninja has them already.
    file(REMOVE_RECURSE "${OUT}/zig-objects")
endfunction()

function(project_version out)
    file(STRINGS "${ROOT}/CMakeLists.txt" line REGEX "^project\\(SkyNetCpp VERSION ")
    if(NOT line MATCHES "VERSION ([0-9.]+)")
        message(FATAL_ERROR "CMakeLists.txt names no version")
    endif()
    set(${out} "${CMAKE_MATCH_1}" PARENT_SCOPE)
endfunction()

# ---- Packages ----------------------------------------------------------------
# `dist` packs every platform this machine builds, each from its own out/
# folder into dist/:
#
#   windows-x64  .zip     on Windows (out/release)
#   linux-x64    .tar.gz  on Linux (out/release), from Windows by Zig
#                         (out/release-linux)
#   macos-<arch> .tar.gz  on macOS only (else GitHub Actions)
#   android      .apk     with ANDROID_HOME: Gradle's signed release APK
#
# Each runs in a `cmake -P` of its own (dist-host, dist-linux, dist-android):
# a failing one loses no other. Only the host's failure fails dist.
set(SELF "${CMAKE_CURRENT_LIST_FILE}")

# The host's package name: windows-x64, linux-x64, macos-<arch>.
function(host_platform out)
    if(HOST MATCHES "^windows")
        set(${out} windows-x64 PARENT_SCOPE)
    elseif(HOST MATCHES "^macos")
        cmake_host_system_information(RESULT platform QUERY OS_PLATFORM)
        set(${out} "macos-${platform}" PARENT_SCOPE)
    else()
        set(${out} linux-x64 PARENT_SCOPE)
    endif()
endfunction()

# A Unix .tar.gz made on Windows, which keeps no exec bit: an mtree list gives
# programs (no extension) and libraries (.so) mode 0755; Windows' bsdtar
# reads it.
function(tar_unix archive name)
    set(dist "${ROOT}/dist")
    set(mtree "#mtree\n./${name} type=dir mode=0755\n")
    file(GLOB_RECURSE entries LIST_DIRECTORIES TRUE RELATIVE "${dist}"
        "${dist}/${name}/*")
    list(SORT entries)
    foreach(entry IN LISTS entries)
        if(entry MATCHES " ")
            message(FATAL_ERROR "No spaces in packed names: ${entry}")
        endif()
        if(IS_DIRECTORY "${dist}/${entry}")
            string(APPEND mtree "./${entry} type=dir mode=0755\n")
            continue()
        endif()

        get_filename_component(file "${entry}" NAME)
        set(mode 0644)
        if(NOT file MATCHES "\\." OR file MATCHES "\\.so(\\.|$)")
            set(mode 0755)
        endif()
        string(APPEND mtree "./${entry} type=file mode=${mode}\n")
    endforeach()

    set(list "${dist}/${name}.mtree")
    file(WRITE "${list}" "${mtree}")
    file(TO_CMAKE_PATH "$ENV{SystemRoot}/System32/tar.exe" tar)
    run("${tar}" -czf "${archive}" -C "${dist}" "@${list}")
    file(REMOVE "${list}")
endfunction()

# dist/<name>/ and its archive: one install component of a preset's build.
# Nothing installed: no archive.
function(pack_component preset component name platform)
    set(dir "${ROOT}/dist/${name}")
    file(REMOVE_RECURSE "${dir}")
    file(REMOVE "${dir}.zip" "${dir}.tar.gz")
    run("${CMAKE_COMMAND}" --install "${OUT}/${preset}" --prefix "${dir}"
        --component ${component})
    file(GLOB files "${dir}/*")
    if(NOT files)
        file(REMOVE_RECURSE "${dir}")
        return()
    endif()

    if(platform MATCHES "^windows")
        set(archive "${dir}.zip")
        file(ARCHIVE_CREATE OUTPUT "${archive}" PATHS "${name}" FORMAT zip
            WORKING_DIRECTORY "${ROOT}/dist")
    elseif(CMAKE_HOST_WIN32)
        set(archive "${dir}.tar.gz")
        tar_unix("${archive}" "${name}")
    else()
        set(archive "${dir}.tar.gz")
        file(ARCHIVE_CREATE OUTPUT "${archive}" PATHS "${name}" FORMAT gnutar
            COMPRESSION GZip WORKING_DIRECTORY "${ROOT}/dist")
    endif()
    message(STATUS "${archive}")
endfunction()

# The game, the master server and the symbols of one platform, from a preset.
function(pack preset platform)
    build(${preset} ${preset})
    project_version(version)
    pack_component(${preset} skynet "skynet-sdl-${version}-${platform}"
        ${platform})
    pack_component(${preset} master "skynet-master-${version}-${platform}"
        ${platform})
    pack_symbols(${preset} "skynet-sdl-${version}-symbols-${platform}")
endfunction()

# dist/<name>.zip: the build's symbols (component symbols), kept apart from
# the game for crash reports. None: no archive.
function(pack_symbols preset name)
    set(dir "${ROOT}/dist/${name}")
    file(REMOVE_RECURSE "${dir}")
    file(REMOVE "${dir}.zip")
    run("${CMAKE_COMMAND}" --install "${OUT}/${preset}" --prefix "${dir}"
        --component symbols)
    file(GLOB files "${dir}/*")
    if(NOT files)
        file(REMOVE_RECURSE "${dir}")
        return()
    endif()

    file(ARCHIVE_CREATE OUTPUT "${dir}.zip" PATHS "${name}" FORMAT zip
        WORKING_DIRECTORY "${ROOT}/dist")
    message(STATUS "${dir}.zip")
endfunction()

# dist/skynet-sdl-<version>-android.apk: Gradle's release APK, signed by the
# keystore SKYNET_KEYSTORE names (android/README.md).
function(pack_android)
    set(apk "${OUT}/android/app/outputs/apk/release/app-release.apk")
    file(REMOVE "${apk}")
    set(ANDROID_VARIANT release)
    include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/android.cmake")
    if(NOT EXISTS "${apk}")
        message(FATAL_ERROR "The release APK is unsigned: set SKYNET_KEYSTORE "
            "(android/README.md)")
    endif()

    project_version(version)
    set(target "${ROOT}/dist/skynet-sdl-${version}-android.apk")
    file(COPY_FILE "${apk}" "${target}")
    message(STATUS "${target}")
endfunction()

# Packages only from the engine the game is tested with (retroeng.lock):
# 1.9.9-1.9.12 shipped an older checkout with a mere configure warning.
function(check_engine)
    file(STRINGS "${ROOT}/cmake/retroeng.lock" locked REGEX "^commit ")
    string(REPLACE "commit " "" locked "${locked}")
    execute_process(COMMAND git rev-parse HEAD
        WORKING_DIRECTORY "${ROOT}/external/retroeng"
        OUTPUT_VARIABLE commit OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE no_git)
    if(no_git OR NOT commit STREQUAL locked)
        message(FATAL_ERROR "external/retroeng is at '${commit}', "
            "cmake/retroeng.lock pins ${locked}: check out the pinned engine "
            "before dist.")
    endif()
endfunction()

function(dist)
    check_engine()
    host_platform(host)
    set(steps "dist-host;${host}")
    if(HOST MATCHES "^windows")
        list(APPEND steps "dist-linux;linux-x64")
    endif()
    list(APPEND steps "dist-android;android")

    set(made "")
    set(failed "")
    set(skipped "")
    if(NOT HOST MATCHES "^macos")
        list(APPEND skipped "macOS (GitHub Actions builds it)")
    endif()
    # steps: pairs of action and platform.
    list(LENGTH steps count)
    math(EXPR last "${count} - 1")
    foreach(i RANGE 0 ${last} 2)
        math(EXPR j "${i} + 1")
        list(GET steps ${i} step)
        list(GET steps ${j} platform)
        if(step STREQUAL "dist-android" AND NOT DEFINED ENV{ANDROID_HOME}
                AND NOT DEFINED ENV{ANDROID_SDK_ROOT})
            list(APPEND skipped "android (no ANDROID_HOME)")
            continue()
        endif()

        message(STATUS "---- ${platform}")
        execute_process(COMMAND "${CMAKE_COMMAND}" -DHOST=${HOST} -P "${SELF}"
            -- ${step} ${CONFIGURE_ARGS} RESULT_VARIABLE result)
        if(result EQUAL 0)
            list(APPEND made ${platform})
        else()
            list(APPEND failed ${platform})
        endif()
    endforeach()

    set(host_failed FALSE)
    if(host IN_LIST failed)
        set(host_failed TRUE)
    endif()

    list(JOIN made ", " made)
    list(JOIN failed ", " failed)
    list(JOIN skipped ", " skipped)
    message(STATUS "Packed: ${made}")
    if(skipped)
        message(STATUS "Skipped: ${skipped}")
    endif()
    if(failed)
        message(WARNING "Failed: ${failed}")
    endif()
    if(host_failed)
        message(FATAL_ERROR "The ${host} package failed")
    endif()
endfunction()

if(ACTION STREQUAL "dev" OR ACTION STREQUAL "release")
    build(${ACTION} ${ACTION})
    message(STATUS "Built in ${OUT}/${ACTION}")
elseif(ACTION STREQUAL "test")
    build(dev test)
    run("${CMAKE_CTEST_COMMAND}" --preset test)
elseif(ACTION STREQUAL "dist")
    dist()
elseif(ACTION STREQUAL "dist-host")
    host_platform(platform)
    pack(release ${platform})
elseif(ACTION STREQUAL "dist-linux")
    pack(release-linux linux-x64)
elseif(ACTION STREQUAL "dist-android")
    pack_android()
elseif(ACTION STREQUAL "android")
    include("${CMAKE_CURRENT_LIST_DIR}/android.cmake")
elseif(ACTION STREQUAL "clean")
    # The tools and Zig's cache stay: no clean changes them.
    file(REMOVE_RECURSE "${OUT}/dev" "${OUT}/release" "${OUT}/release-linux"
        "${OUT}/android" "${OUT}/deps" "${OUT}/zig-objects")
else()
    message(FATAL_ERROR
        "Unknown action ${ACTION}: dev, release, test, dist, dist-host, "
        "dist-linux, dist-android, android or clean")
endif()
