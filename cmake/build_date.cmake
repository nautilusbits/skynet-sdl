# SKYNET_BUILD_DATE (yyyy-mm-dd): the date of the commit being built, so the same
# sources give the same program on any day; SOURCE_DATE_EPOCH when it is set,
# today without git.

set(SKYNET_BUILD_DATE "")
if(DEFINED ENV{SOURCE_DATE_EPOCH})
    string(TIMESTAMP SKYNET_BUILD_DATE "%Y-%m-%d" UTC)
else()
    find_package(Git QUIET)
    if(GIT_FOUND)
        execute_process(COMMAND "${GIT_EXECUTABLE}" log -1 --format=%cs
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            OUTPUT_VARIABLE SKYNET_BUILD_DATE
            OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    endif()
endif()
if(NOT SKYNET_BUILD_DATE)
    string(TIMESTAMP SKYNET_BUILD_DATE "%Y-%m-%d" UTC)
endif()
