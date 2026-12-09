# skynet_linux_sysroot(out): unpacks the packages of linux-sysroot.lock, once,
# and returns their folder. No libc: Zig brings its own.
#
# On Linux the sysroot's own pkgconf and wayland-scanner run in it. On Windows
# (the release-linux preset) Zig compiles them from the lock's sources:
# <root>/bin/pkgconf.exe and wayland-scanner.exe, with skynet_sysroot_env.

set(SKYNET_SYSROOT_URL https://snapshot.debian.org/archive/debian/20240831T000000Z)

# Downloads a file of the snapshot and checks its SHA-256.
function(skynet_sysroot_fetch path sha256 file)
    foreach(attempt RANGE 1 3)
        file(DOWNLOAD "${SKYNET_SYSROOT_URL}/${path}" "${file}"
            TLS_VERIFY ON STATUS status)
        list(GET status 0 code)
        if(code EQUAL 0)
            break()
        endif()
    endforeach()
    if(NOT code EQUAL 0)
        message(FATAL_ERROR "${path}: ${status}")
    endif()
    file(SHA256 "${file}" actual)
    if(NOT actual STREQUAL sha256)
        message(FATAL_ERROR "Wrong SHA-256 of ${path}: ${actual}")
    endif()
endfunction()

# A program of the sysroot, run with the sysroot's libraries.
function(skynet_sysroot_program root name)
    file(WRITE "${root}/bin/${name}" "#!/bin/sh
lib=\"${root}/usr/lib/x86_64-linux-gnu\"
export LD_LIBRARY_PATH=\"$lib\" PKG_CONFIG_SYSROOT_DIR=\"${root}\"
export PKG_CONFIG_LIBDIR=\"$lib/pkgconfig:${root}/usr/share/pkgconfig\"
exec \"${root}/usr/bin/${name}\" \"$@\"
")
    file(CHMOD "${root}/bin/${name}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
endfunction()

# Compiles a Windows program with Zig; fails the configure on an error.
function(skynet_sysroot_compile exe)
    execute_process(COMMAND "${SKYNET_ZIG}" cc -target x86_64-windows-gnu -O2
            -o "${exe}" ${ARGN}
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "${exe}:\n${output}")
    endif()
endfunction()

# pkgconf and wayland-scanner for a Windows host, from the "source" lines.
function(skynet_sysroot_tools root lock)
    set(src "${root}/src")
    file(STRINGS "${lock}" lines REGEX "^source ")
    foreach(line IN LISTS lines)
        string(REPLACE " " ";" line "${line}")
        list(GET line 1 sha256)
        list(GET line 2 path)
        get_filename_component(name "${path}" NAME)
        skynet_sysroot_fetch("${path}" ${sha256} "${src}/${name}")
        # Expat's archive holds symbolic links; its library needs none.
        set(patterns "")
        if(name MATCHES "^expat")
            set(patterns PATTERNS "*/expat/lib/*")
        endif()
        file(ARCHIVE_EXTRACT INPUT "${src}/${name}" DESTINATION "${src}" ${patterns})
    endforeach()

    file(MAKE_DIRECTORY "${root}/bin")

    # pkgconf: its build writes config.h; these are all the CLI reads.
    file(GLOB pkgconf "${src}/pkgconf-*")
    file(WRITE "${pkgconf}/libpkgconf/config.h" "#define PACKAGE_NAME \"pkgconf\"
#define PACKAGE_VERSION \"1.8.1\"
#define PACKAGE_BUGREPORT \"\"
#define PKG_DEFAULT_PATH \"\"
#define PERSONALITY_PATH \"\"
#define SYSTEM_INCLUDEDIR \"/usr/include\"
#define SYSTEM_LIBDIR \"/usr/lib\"
")
    file(GLOB lib_sources "${pkgconf}/libpkgconf/*.c")
    skynet_sysroot_compile("${root}/bin/pkgconf.exe" -DHAVE_STRNDUP
        -DPKGCONFIG_IS_STATIC "-I${pkgconf}" "-I${pkgconf}/libpkgconf"
        ${lib_sources} "${pkgconf}/cli/main.c" "${pkgconf}/cli/getopt_long.c"
        "${pkgconf}/cli/renderer-msvc.c")

    # wayland-scanner without libxml's DTD check, with a static expat.
    file(GLOB wayland "${src}/wayland-*")
    file(GLOB expat "${src}/*/expat/lib")
    skynet_sysroot_compile("${root}/bin/wayland-scanner.exe" -DHAVE_LIBXML=0
        -DXML_STATIC -DXML_POOR_ENTROPY "-I${expat}" "-I${wayland}/src"
        "${wayland}/src/scanner.c" "${wayland}/src/wayland-util.c"
        "${expat}/xmlparse.c" "${expat}/xmlrole.c" "${expat}/xmltok.c")
    file(REMOVE_RECURSE "${src}")
endfunction()

# pkgconf.exe reads its paths from the environment of the configure.
function(skynet_sysroot_env root)
    set(lib "${root}/usr/lib/x86_64-linux-gnu")
    set(ENV{PKG_CONFIG_SYSROOT_DIR} "${root}")
    set(ENV{PKG_CONFIG_LIBDIR} "${lib}/pkgconfig;${root}/usr/share/pkgconfig")
    # Windows pkgconf takes the prefix from the .pc file's folder by default.
    set(ENV{PKG_CONFIG_DONT_DEFINE_PREFIX} 1)
endfunction()

function(skynet_linux_sysroot out)
    set(lock "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/linux-sysroot.lock")
    file(SHA256 "${lock}" key)
    string(SUBSTRING "${key}" 0 12 key)
    set(root "${SKYNET_DEPS_DIR}/sysroot-${key}")
    set(${out} "${root}" PARENT_SCOPE)
    if(EXISTS "${root}/done.txt")
        return()
    endif()

    message(STATUS "Linux headers: fetching")
    file(REMOVE_RECURSE "${root}")
    file(STRINGS "${lock}" lines REGEX "^[0-9a-f]")
    foreach(line IN LISTS lines)
        string(REPLACE " " ";" line "${line}")
        list(GET line 0 sha256)
        list(GET line 1 path)
        set(deb "${root}/deb/${sha256}")
        skynet_sysroot_fetch("${path}" ${sha256} "${deb}.deb")

        # A .deb is an archive of archives; data.tar holds the files.
        file(ARCHIVE_EXTRACT INPUT "${deb}.deb" DESTINATION "${deb}")
        file(GLOB data "${deb}/data.tar*")
        file(ARCHIVE_EXTRACT INPUT "${data}" DESTINATION "${root}")
    endforeach()

    if(CMAKE_HOST_WIN32)
        skynet_sysroot_tools("${root}" "${lock}")
    else()
        skynet_sysroot_program("${root}" pkgconf)
        skynet_sysroot_program("${root}" wayland-scanner)
    endif()
    file(REMOVE_RECURSE "${root}/deb")
    file(WRITE "${root}/done.txt" "")
endfunction()
