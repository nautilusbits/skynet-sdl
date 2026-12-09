# The game's file formats: pure parsing, no SDL and no renderer.
add_library(skynet_formats STATIC
    ais_data.cpp
    briefing.cpp
    bsa.cpp
    cfa_file.cpp
    controls_dat.cpp
    fnt_font.cpp
    game_data.cpp
    hmi_file.cpp
    img_file.cpp
    le_executable.cpp
    map_file.cpp
    map_writer.cpp
    md5.cpp
    model3d.cpp
    net_level_list.cpp
    palette.cpp
    prs_file.cpp
    text_lines.cpp
    texture_bank.cpp
    texture_stack.cpp
    transfrm_prs.cpp
    vid_file.cpp
    wld_file.cpp
    wld_fit.cpp
    wld_terrain.cpp
)
target_include_directories(skynet_formats PUBLIC "${SKYNET_SOURCE_ROOT}")
target_link_libraries(skynet_formats PUBLIC retroeng_core PRIVATE skynet_warnings)
