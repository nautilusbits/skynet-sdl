# How it is drawn: the level, the ENHANCED look, the actors and the weapons.
# The enhanced look's sky assets (assets/sky/*): the night moon's grey, embedded
# as src/data does its tables.
file(GLOB SKYNET_SKY_FILES CONFIGURE_DEPENDS
     "${PROJECT_SOURCE_DIR}/assets/sky/*")
list(SORT SKYNET_SKY_FILES)
set(SKYNET_EMBEDDED_SKY_SOURCE
    "${CMAKE_CURRENT_BINARY_DIR}/generated/embedded_sky.cpp")
include("${PROJECT_SOURCE_DIR}/cmake/embed_sky.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
             ${SKYNET_SKY_FILES})

add_library(skynet_render STATIC
    actors/avatar_renderer.cpp
    actors/cockpit_renderer.cpp
    actors/dm_nav_lines.cpp
    actors/enemy_renderer.cpp
    enhanced/atmosphere.cpp
    enhanced/cloud_drift.cpp
    enhanced/effect_preview.cpp
    enhanced/effect_table.cpp
    enhanced/enhanced_effects.cpp
    enhanced/fire_flames.cpp
    enhanced/game_lights.cpp
    enhanced/impact_effects.cpp
    enhanced/irradiance_files.cpp
    enhanced/irradiance_job.cpp
    enhanced/irradiance_scene.cpp
    enhanced/lamp_shadows.cpp
    enhanced/light_gather.cpp
    enhanced/look_grade.cpp
    enhanced/look_lighting.cpp
    enhanced/reflection_files.cpp
    enhanced/reflection_placement.cpp
    enhanced/seam_weld.cpp
    enhanced/shot_lights.cpp
    enhanced/starry_sky.cpp
    enhanced/sunset_sky.cpp
    kept_set.cpp
    level.cpp
    weapons/laser_scope.cpp
    weapons/view_model.cpp
    weapons/view_model_models.cpp
    weapons/view_model_motion.cpp
    weapons/weapon_renderer.cpp
    "${SKYNET_EMBEDDED_SKY_SOURCE}"
)
target_include_directories(skynet_render PUBLIC "${SKYNET_SOURCE_ROOT}")
target_link_libraries(skynet_render
    PUBLIC skynet_net skynet_settings retroeng_render
    PRIVATE skynet_warnings)
