# What `build dist` packs (cmake --install <build> --component skynet): the
# exes (SDL3 is static in them) and the licences, all in one folder; component
# symbols: the Windows PDBs, packed apart; component master: the master
# server's package.

if(ANDROID)
    return()
endif()

install(TARGETS skynet skynet_edit RUNTIME DESTINATION . COMPONENT skynet)
# The editor's Place panel descriptions, beside it.
install(FILES assets/editor/prop_info.json DESTINATION . COMPONENT skynet)
if(WIN32)
    # The PDBs hold this machine's paths: they go to the symbols package, not
    # the game's. Without them a crash report gives module+offset, resolved
    # later against them.
    install(FILES "$<TARGET_FILE_DIR:skynet>/skynet-sdl.pdb"
        "$<TARGET_FILE_DIR:skynet_edit>/skynetedit.pdb"
        DESTINATION . COMPONENT symbols)
    if(TARGET skynet_master)
        install(FILES "$<TARGET_FILE_DIR:skynet_master>/skynet-master.pdb"
            DESTINATION . COMPONENT symbols)
    endif()
endif()

# ---- Master server ----------------------------------------------------------
# Its own package (component master): the exe without SDL3 or game data, the
# sample config and the notices. The game gets the sample masters list; a
# real masters.txt is never shipped.
install(FILES assets/config/masters.sample.txt DESTINATION . COMPONENT skynet)
if(TARGET skynet_master)
    install(TARGETS skynet_master RUNTIME DESTINATION . COMPONENT master)
    install(FILES assets/config/master.sample.json THIRD-PARTY-NOTICES.txt
        DESTINATION . COMPONENT master)
endif()

# ---- Licences ----------------------------------------------------------------
install(FILES THIRD-PARTY-NOTICES.txt DESTINATION . COMPONENT skynet)
function(skynet_licence name file)
    if(EXISTS "${file}")
        install(FILES "${file}" DESTINATION licences RENAME "${name}.txt"
            COMPONENT skynet)
    endif()
endfunction()
# A source build: the sources the engine fetched.
if(NOT SKYNET_RETROENG_SDK)
    include(FetchContent)
    FetchContent_GetProperties(SDL3)
    FetchContent_GetProperties(imgui)
    skynet_licence(SDL3 "${sdl3_SOURCE_DIR}/LICENSE.txt")
    skynet_licence(DearImGui "${imgui_SOURCE_DIR}/LICENSE.txt")
endif()
# The SDK's own licence, and its notices: SDL3 and Dear ImGui are inside it.
if(SKYNET_RETROENG_SDK)
    skynet_licence(RetroEng "${SKYNET_RETROENG_SDK}/LICENSE.txt")
    skynet_licence(RetroEng-third-party
        "${SKYNET_RETROENG_SDK}/THIRD-PARTY-NOTICES.txt")
endif()
skynet_licence(recastnavigation "${RECASTNAVIGATION}/License.txt")
