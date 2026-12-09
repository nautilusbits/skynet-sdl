# Sound and music.
add_library(skynet_audio STATIC
    hmi_sequencer.cpp
    instruments.cpp
    meltysynth/effects.cpp
    meltysynth/sound_font.cpp
    meltysynth/synthesizer.cpp
    meltysynth/voice.cpp
    midi_synth.cpp
    movie_cues.cpp
    music_player.cpp
    music_tracks.cpp
    player_sounds.cpp
    sound_bank.cpp
    sound_event.cpp
    sound_fonts.cpp
    sound_ids.cpp
    sound_mods.cpp
    soundfont_synth.cpp
    wav_writer.cpp
)
target_include_directories(skynet_audio PUBLIC "${SKYNET_SOURCE_ROOT}")
target_link_libraries(skynet_audio
    PUBLIC skynet_core skynet_data retroeng_core retroeng_audio Threads::Threads
    PRIVATE skynet_warnings)
