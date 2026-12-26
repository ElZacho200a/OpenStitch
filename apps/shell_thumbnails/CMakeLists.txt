# Vignettes des .osp et des fichiers machine dans l'Explorateur Windows.
# Le dessin est une bibliothèque portable et testable ; seule l'enveloppe COM demande Windows.
add_library(openstitch_thumbnail_render STATIC thumbnail.cpp)
add_library(openstitch::thumbnail_render ALIAS openstitch_thumbnail_render)
target_include_directories(openstitch_thumbnail_render PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(openstitch_thumbnail_render
    PUBLIC openstitch::core
    PRIVATE openstitch::formats openstitch::project_io openstitch::stitch_generation
            openstitch::stitch_render openstitch::warnings
)

if(WIN32)
    configure_file(version.rc.in version.rc @ONLY)
    add_library(openstitch_thumbnails MODULE
        dll.cpp exports.def "${CMAKE_CURRENT_BINARY_DIR}/version.rc")
    target_link_libraries(openstitch_thumbnails
        PRIVATE openstitch::thumbnail_render openstitch::warnings shlwapi ole32 gdi32)
    target_compile_definitions(openstitch_thumbnails PRIVATE NOMINMAX)
    # Déployée avec ses dépendances dans son propre dossier : installer.iss le copie tel quel.
    openstitch_deploy_msvc_runtime(openstitch_thumbnails)
endif()
