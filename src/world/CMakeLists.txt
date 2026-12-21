# A map: its ground, collision, navigation, scripts and baking.
add_library(skynet_world STATIC
    baking/bake_inputs.cpp
    baking/block_store.cpp
    baking/map_baker.cpp
    baking/map_block.cpp
    baking/map_ground.cpp
    baking/mover_faces.cpp
    behaviour/act_rules.cpp
    behaviour/behaviour_events.cpp
    behaviour/behaviour_model.cpp
    behaviour/dynamic_colliders.cpp
    behaviour/level_behaviour.cpp
    behaviour/mission_progress.cpp
    behaviour/path_vehicle.cpp
    collision/level_collision.cpp
    collision/sprite_floor.cpp
    lights/emissive_lamps.cpp
    lights/indoor_shading.cpp
    lights/lamp_spots.cpp
    lights/level_lights.cpp
    lights/light_json.cpp
    lights/mast_lamps.cpp
    missions/mission_generator.cpp
    missions/torpedo_ride.cpp
    missions/vehicle_mode.cpp
    navigation/nav_cache.cpp
    navigation/nav_drops.cpp
    navigation/nav_joins.cpp
    navigation/nav_lines.cpp
    navigation/nav_mesh.cpp
    navigation/nav_query.cpp
    navigation/nav_recast.cpp
    night_moon.cpp
    sprite_rules.cpp
    terrain.cpp
    visibility/cell_pvs.cpp
    visibility/pvs_view.cpp
    water/water_breath.cpp
    water/water_level.cpp
    water/water_look.cpp
)
target_include_directories(skynet_world PUBLIC "${SKYNET_SOURCE_ROOT}")
target_link_libraries(skynet_world
    PUBLIC skynet_assets skynet_audio retroeng_physics
    PRIVATE recast detour skynet_warnings)
