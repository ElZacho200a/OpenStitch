# Police de l'interface hors Windows : Selawik 1.01 (Microsoft, OFL-1.1), aux mêmes chasses que
# Segoe UI. Archive officielle, vérifiée par SHA-256 ; non utilisée sous Windows, qui a Segoe UI.
# Sans réseau : -DOPENSTITCH_SELAWIK_ZIP=<archive déjà téléchargée>.
set(OPENSTITCH_UI_FONT_FILES "")
if(NOT WIN32)
    include(FetchContent)
    set(OPENSTITCH_SELAWIK_ZIP
        "https://github.com/microsoft/Selawik/releases/download/1.01/Selawik_Release.zip"
        CACHE STRING "Archive Selawik 1.01 (URL ou fichier local)")
    FetchContent_Declare(selawik
        URL "${OPENSTITCH_SELAWIK_ZIP}"
        URL_HASH SHA256=3f62c51e05e3b5a1e6241cf92a371f0be2ea1183aa87b30718bbd40832a8d423)
    FetchContent_MakeAvailable(selawik)
    foreach(file selawk selawkb selawkl selawksb selawksl)
        file(GLOB_RECURSE found "${selawik_SOURCE_DIR}/${file}.ttf")
        if(NOT found)
            message(FATAL_ERROR "Selawik : ${file}.ttf absent de l'archive")
        endif()
        list(GET found 0 found)
        # Copie à un endroit fixe : l'alias de ressource ne dépend pas de l'archive.
        configure_file("${found}" "${CMAKE_BINARY_DIR}/ui-fonts/${file}.ttf" COPYONLY)
        list(APPEND OPENSTITCH_UI_FONT_FILES "${CMAKE_BINARY_DIR}/ui-fonts/${file}.ttf")
    endforeach()
endif()
