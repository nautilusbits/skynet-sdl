# Textures, models and what the mods replace.
add_subdirectory(upscale)

add_library(skynet_assets STATIC
    emission_classifier.cpp
    fire_sprites.cpp
    hud_art.cpp
    missions/mission_file.cpp
    missions/mission_table.cpp
    missions/mod_missions.cpp
    model_mesh.cpp
    mods/animated_lods.cpp
    mods/hd_detail.cpp
    mods/hd_texture.cpp
    mods/hires_textures.cpp
    mods/kept_surfaces.cpp
    mods/lod_mesh.cpp
    mods/lod_settings.cpp
    mods/map_layer.cpp
    mods/map_terrains.cpp
    mods/material_guess.cpp
    mods/material_table.cpp
    mods/materials.cpp
    mods/mod_content.cpp
    mods/mod_maps.cpp
    mods/mod_rules.cpp
    mods/model_replacement.cpp
    mods/relief_maps.cpp
    mods/replacement_mesh.cpp
    mods/replacement_surface.cpp
    mods/robot_replacement.cpp
    mods/sprite_model_view.cpp
    mods/sprite_models.cpp
    static_batch.cpp
    texture_store.cpp
)
target_include_directories(skynet_assets PUBLIC "${SKYNET_SOURCE_ROOT}")
target_link_libraries(skynet_assets
    PUBLIC skynet_core skynet_data skynet_storage skynet_upscale retroeng_render
    PRIVATE skynet_warnings)
