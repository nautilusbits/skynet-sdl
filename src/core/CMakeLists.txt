# What every module uses: the looks, interpolation, progress, the profiler zones.
add_library(skynet_core STATIC
    game_zones.cpp
    load_progress.cpp
    number_text.cpp
)
target_include_directories(skynet_core PUBLIC "${SKYNET_SOURCE_ROOT}")
target_link_libraries(skynet_core
    PUBLIC retroeng_core
    PRIVATE skynet_warnings)
