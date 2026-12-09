# The HUD, the menus, the automap and the developers' overlays.
add_library(skynet_ui STATIC
    automap/automap_index.cpp
    automap/automap_light.cpp
    automap/automap_screen.cpp
    automap/automap_view.cpp
    devtools/editor_link.cpp
    devtools/game_lines.cpp
    devtools/game_samples.cpp
    devtools/objective_pointer.cpp
    hud/dm_hud.cpp
    hud/dos_hud.cpp
    hud/dos_hud_modern.cpp
    hud/end_banner.cpp
    hud/modern_layout.cpp
    hud/reticle_shape.cpp
    hud/scanner_view.cpp
    hud/touch_layout.cpp
    hud/touch_view.cpp
    menu/avatar_preview.cpp
    menu/data_notice.cpp
    menu/detail_guess.cpp
    menu/display_screen.cpp
    menu/dos_dialog.cpp
    menu/enhanced_options.cpp
    menu/enhanced_screen.cpp
    menu/gameplay_screen.cpp
    menu/list_scroll.cpp
    menu/menu_frame.cpp
    menu/menu_input.cpp
    menu/menu_painter.cpp
    menu/menu_system.cpp
    menu/menu_system_open.cpp
    menu/mission_screen.cpp
    menu/mods_screen.cpp
    menu/mouse_screen.cpp
    menu/movie_screen.cpp
    menu/net_screens.cpp
    menu/pad_bind_screen.cpp
    menu/screens.cpp
    menu/server_status_screen.cpp
    menu/stereo_options.cpp
    menu/stereo_screen.cpp
    menu/tactical_preview.cpp
    menu/title_art.cpp
    menu/touch_editor.cpp
    menu/touch_layout_screen.cpp
    menu/view_styles.cpp
)
target_include_directories(skynet_ui PUBLIC "${SKYNET_SOURCE_ROOT}")
target_link_libraries(skynet_ui
    PUBLIC skynet_render skynet_settings retroeng_platform
    PRIVATE skynet_warnings)
target_compile_definitions(skynet_ui PRIVATE
    SKYNET_VERSION="${PROJECT_VERSION}")
