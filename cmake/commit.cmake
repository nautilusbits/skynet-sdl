# SKYNET_FULL_VERSION: the version and the commit, as C#'s
# InformationalVersion ("1.6.2+<sha>"), for the log's [Start] line and the
# cache (storage/cache_version.h). Only the exes' main.cpp get it, so a new
# commit does not rebuild the game.
find_package(Git QUIET)
set(SKYNET_COMMIT "")
if(GIT_FOUND)
    execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        OUTPUT_VARIABLE SKYNET_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
    # A new commit configures again, so the line names the built one.
    execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse --git-path HEAD
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        OUTPUT_VARIABLE SKYNET_GIT_HEAD OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
    execute_process(COMMAND "${GIT_EXECUTABLE}" symbolic-ref -q HEAD
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        OUTPUT_VARIABLE SKYNET_GIT_REF OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
    set(SKYNET_GIT_WATCH "${SKYNET_GIT_HEAD}")
    if(SKYNET_GIT_REF)
        execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse
                --git-path "${SKYNET_GIT_REF}"
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
            OUTPUT_VARIABLE SKYNET_GIT_REF_FILE
            OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        list(APPEND SKYNET_GIT_WATCH "${SKYNET_GIT_REF_FILE}")
    endif()
    foreach(watched IN LISTS SKYNET_GIT_WATCH)
        get_filename_component(watched "${watched}" ABSOLUTE
            BASE_DIR "${PROJECT_SOURCE_DIR}")
        if(EXISTS "${watched}")
            set_property(DIRECTORY APPEND PROPERTY
                CMAKE_CONFIGURE_DEPENDS "${watched}")
        endif()
    endforeach()
endif()
set(SKYNET_FULL_VERSION "${PROJECT_VERSION}")
if(SKYNET_COMMIT)
    set(SKYNET_FULL_VERSION "${PROJECT_VERSION}+${SKYNET_COMMIT}")
endif()
