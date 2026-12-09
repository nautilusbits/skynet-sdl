# What the player chose: the settings and their file.
add_library(skynet_settings STATIC
    menu_settings.cpp
)
target_include_directories(skynet_settings PUBLIC "${SKYNET_SOURCE_ROOT}")
target_link_libraries(skynet_settings
    PUBLIC skynet_net retroeng_platform retroeng_render
    PRIVATE skynet_warnings)
