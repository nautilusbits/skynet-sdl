# The hi-res texture pipeline: what a texture goes through around the
# engine's upscaler (retroeng::platform::EsrganTool).
add_library(skynet_upscale STATIC
    texture_pipeline.cpp
)
target_include_directories(skynet_upscale PUBLIC "${SKYNET_SOURCE_ROOT}")
target_link_libraries(skynet_upscale
    PUBLIC skynet_formats retroeng_core retroeng_platform
    PRIVATE skynet_warnings)
