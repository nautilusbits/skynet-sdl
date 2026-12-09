# CMake's rules where Zig differs from the GNU tools (zig.cmake names this file;
# CMake reads it after its own platform files).

foreach(lang C CXX)
    set(CMAKE_${lang}_ARCHIVE_CREATE "<CMAKE_AR> ar qc <TARGET> <OBJECTS>")
    set(CMAKE_${lang}_ARCHIVE_APPEND "<CMAKE_AR> ar q <TARGET> <OBJECTS>")
    set(CMAKE_${lang}_ARCHIVE_FINISH "<CMAKE_RANLIB> ranlib <TARGET>")
    # Zig's clang ignores -mwindows.
    if(WIN32)
        set(CMAKE_${lang}_CREATE_WIN32_EXE "-Wl,--subsystem,windows")
    endif()
endforeach()

# Zig links Windows exes with lld-link and passes it neither /OPT:REF nor
# /OPT:ICF; lld-link reads them from its LINK variable, as MSVC's link does.
if(WIN32)
    set(CMAKE_RC_COMPILE_OBJECT
        "<CMAKE_RC_COMPILER> rc <DEFINES> <INCLUDES> /fo <OBJECT> <SOURCE>")
    if(CMAKE_BUILD_TYPE STREQUAL "Release")
        foreach(lang C CXX)
            set(CMAKE_${lang}_LINKER_LAUNCHER
                "${CMAKE_COMMAND};-E;env;LINK=/OPT:REF /OPT:ICF")
        endforeach()
    endif()
endif()
