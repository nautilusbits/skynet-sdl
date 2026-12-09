# The tables the DOS program keeps in its image, shipped as assets/tables and
# embedded in the binary, with the mods' tables and robots laid over them.
file(GLOB SKYNET_TABLE_FILES CONFIGURE_DEPENDS
     "${PROJECT_SOURCE_DIR}/assets/tables/*.json")
list(SORT SKYNET_TABLE_FILES)
set(SKYNET_EMBEDDED_TABLE_SOURCE
    "${CMAKE_CURRENT_BINARY_DIR}/generated/embedded_tables.cpp")
include("${PROJECT_SOURCE_DIR}/cmake/embed_tables.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
             ${SKYNET_TABLE_FILES})

# The shipped enhanced-look material tables (assets/materials/*.json), embedded
# the same way.
file(GLOB SKYNET_MATERIAL_FILES CONFIGURE_DEPENDS
     "${PROJECT_SOURCE_DIR}/assets/materials/*.json")
list(SORT SKYNET_MATERIAL_FILES)
set(SKYNET_EMBEDDED_MATERIAL_SOURCE
    "${CMAKE_CURRENT_BINARY_DIR}/generated/embedded_materials.cpp")
include("${PROJECT_SOURCE_DIR}/cmake/embed_materials.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
             ${SKYNET_MATERIAL_FILES})

# G1: the enhanced look's hand-placed lights (assets/lights/*.json), embedded
# the same way.
file(GLOB SKYNET_LIGHT_FILES CONFIGURE_DEPENDS
     "${PROJECT_SOURCE_DIR}/assets/lights/*.json")
list(SORT SKYNET_LIGHT_FILES)
set(SKYNET_EMBEDDED_LIGHT_SOURCE
    "${CMAKE_CURRENT_BINARY_DIR}/generated/embedded_lights.cpp")
include("${PROJECT_SOURCE_DIR}/cmake/embed_lights.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
             ${SKYNET_LIGHT_FILES})

add_library(skynet_data STATIC
    game_tables.cpp
    location_names.cpp
    mod_robots.cpp
    table_schemas.cpp
    "${SKYNET_EMBEDDED_TABLE_SOURCE}"
    "${SKYNET_EMBEDDED_MATERIAL_SOURCE}"
    "${SKYNET_EMBEDDED_LIGHT_SOURCE}"
)
target_include_directories(skynet_data PUBLIC "${SKYNET_SOURCE_ROOT}")
target_link_libraries(skynet_data PUBLIC skynet_formats PRIVATE skynet_warnings)
