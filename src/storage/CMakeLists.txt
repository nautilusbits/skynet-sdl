# The game's folders and the known data versions.
add_library(skynet_storage STATIC
    cache_version.cpp
    data_dialogs.cpp
    data_root.cpp
    data_versions.cpp
    known_data.cpp
    storage_choice.cpp
    tree_paths.cpp
    user_folder.cpp
)
target_include_directories(skynet_storage PUBLIC "${SKYNET_SOURCE_ROOT}")
target_link_libraries(skynet_storage
    PUBLIC skynet_formats retroeng_core
    PRIVATE retroeng_platform skynet_warnings)
