# Experimental Qt Quick shell; core and the Widgets executable remain independently buildable.
find_package(Qt6 6.8 COMPONENTS Quick QuickControls2 Qml Network QUIET)
if(NOT TARGET Qt6::Quick OR NOT TARGET Qt6::QuickControls2 OR NOT TARGET Qt6::Network OR NOT TARGET openstitch::companion_backends)
    message(STATUS "OpenStitch Studio disabled: Qt 6.8 Quick / QuickControls2 not available")
    return()
endif()

set(CMAKE_AUTOMOC ON)
add_library(openstitch_studio_ui STATIC
    studio_controller.cpp perf_log.cpp studio_controller.hpp
    qml_dev_loader.cpp qml_dev_loader.hpp
    usage_controller.cpp usage_controller.hpp
    history_controller.cpp history_controller.hpp
    action_controller.cpp action_controller.hpp
    edit_controller.cpp edit_controller.hpp
    file_controller.cpp file_controller.hpp
    inspector_controller.cpp inspector_controller.hpp
    recipe_swatch_provider.cpp recipe_swatch_provider.hpp
    gpu_canvas.cpp gpu_canvas.hpp
    frame_probe.cpp frame_probe.hpp
    canvas_renderer.cpp canvas_renderer.hpp
    realistic_scene.cpp realistic_scene.hpp
    thread_textures.cpp thread_textures.hpp
    view_controller.cpp view_controller.hpp
    analysis_controller.cpp analysis_controller.hpp
    thread_controller.cpp thread_controller.hpp
    image_controller.cpp image_controller.hpp
    image_controller_palette.cpp
    region_controller.cpp region_controller.hpp
    colour_plan_controller.cpp colour_plan_controller.hpp
    detail_zone_controller.cpp detail_zone_controller.hpp
    object_pick_controller.cpp object_pick_controller.hpp
    satin_controller.cpp satin_controller.hpp
    fade_controller.cpp fade_controller.hpp
    boundary_blend_controller.cpp boundary_blend_controller.hpp
    point_edit_controller.cpp point_edit_controller.hpp
    tool_controller.cpp tool_controller.hpp
    warp_tool.cpp warp_tool.hpp
    bucket_tool.cpp bucket_tool.hpp
    vector_controller.cpp vector_controller.hpp
    workspace_controller.cpp workspace_controller.hpp
    vector_space_controller.cpp vector_space_controller.hpp
    layers/vector_layer.cpp layers/vector_layer.hpp
    companion_controller.cpp companion_controller.hpp
    preferences_controller.cpp preferences_controller.hpp
    theme_controller.cpp theme_controller.hpp
    studio_fonts.cpp studio_fonts.hpp
    help_controller.cpp help_controller.hpp
    digitize_gestures.cpp digitize_gestures.hpp
    pull_controller.cpp pull_controller.hpp
    production_sheet_document.cpp production_sheet_document.hpp
    production_sheet_controller.cpp production_sheet_controller.hpp
    applique_controller.cpp applique_controller.hpp
    fix_controller.cpp fix_controller.hpp
    image_space_controller.cpp image_space_controller.hpp
    layers/source_image_layer.cpp layers/source_image_layer.hpp
    points_space_controller.cpp points_space_controller.hpp
    segmentation_space_controller.cpp segmentation_space_controller.hpp
    layers/region_layer.cpp layers/region_layer.hpp)
add_library(openstitch::studio_ui ALIAS openstitch_studio_ui)
# Thèmes livrés (resources/themes) : repli quand le Studio tourne depuis le dossier de build.
target_compile_definitions(openstitch_studio_ui PRIVATE
    OPENSTITCH_THEMES_SOURCE_DIR="${PROJECT_SOURCE_DIR}/resources/themes"
    # Rendu photo (RENDER-PBR-01 lot D) : script de ray tracing, repli depuis le dossier de build.
    OPENSTITCH_RAYTRACE_SOURCE_SCRIPT="${PROJECT_SOURCE_DIR}/tools/raytrace/render_mitsuba.py")
target_include_directories(openstitch_studio_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(openstitch_studio_ui PUBLIC openstitch::desktop_v2_core
    openstitch::ai_segmentation openstitch::companion_backends
    openstitch::desktop_v2_live Qt6::Network Qt6::Quick
    Qt6::QuickControls2 PRIVATE openstitch::warnings openstitch::lettering
    # qTriangulate (layers/vector_layer.cpp) : formes vectorielles en triangles pour le GPU.
    Qt6::GuiPrivate
    # QZipReader / QZipWriter (theme_controller.cpp) : import et export des archives de thèmes.
    Qt6::CorePrivate)
# SCRIPT-01 : panneau « Script » (script Python sur la sélection) seulement si CPython
# embarqué est disponible ; sinon le panneau reste masqué (aucun contexte `selectionScript`).
if(TARGET openstitch_scripting)
    target_sources(openstitch_studio_ui PRIVATE script_controller.cpp script_controller.hpp)
    target_link_libraries(openstitch_studio_ui PUBLIC openstitch::scripting)
    target_compile_definitions(openstitch_studio_ui PUBLIC OPENSTITCH_HAS_SCRIPTING)
endif()

# RENDER-PBR-01 : shader de fil du rendu réaliste (opt-in OPENSTITCH_THREAD_SHADER=1). Sans le
# module qtshadertools, le Studio garde les matériaux de texture standard (aucun chemin perdu).
find_package(Qt6 6.8 COMPONENTS ShaderTools QUIET)
if(TARGET Qt6::ShaderTools)
    qt_add_shaders(openstitch_studio_ui "studio_thread_shaders"
        PREFIX "/studio"
        BATCHABLE
        FILES shaders/thread.vert shaders/thread.frag)
    target_compile_definitions(openstitch_studio_ui PRIVATE OPENSTITCH_HAS_THREAD_SHADER=1)
endif()

# BUILD-OPT-01.3 : QML externe + rechargement a chaud (Studio Dev). Opt-in, OFF par defaut ; meme
# active, jamais compile pour une config Release (garde-fou aussi dans qml_dev_loader.cpp) et
# il faut en plus OPENSTITCH_DEV_QML=1 a l'execution. Les ressources embarquees restent inchangees.
option(OPENSTITCH_STUDIO_DEV_QML "Studio Dev : charger qml/ depuis le disque et recharger a chaud" OFF)
if(OPENSTITCH_STUDIO_DEV_QML)
    target_compile_definitions(openstitch_studio_ui PRIVATE
        "$<$<NOT:$<CONFIG:Release,MinSizeRel,RelWithDebInfo>>:OPENSTITCH_STUDIO_DEV_QML_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/qml\">")
endif()

set(studio_qml_files
    qml/Main.qml qml/HistoryPanel.qml qml/Theme.qml qml/StudioButton.qml qml/StudioIcon.qml
    qml/StudioBrand.qml qml/StudioStartupBrand.qml
    qml/StudioLabel.qml qml/StudioPanel.qml qml/StudioToolTip.qml qml/StudioTextField.qml
    qml/StudioCheckBox.qml qml/StudioSwitch.qml qml/StudioSlider.qml qml/StudioSpinBox.qml
    qml/StudioComboBox.qml qml/StudioCard.qml qml/ThemedSurface.qml qml/StudioPopupBackground.qml
    qml/StudioPopupEnter.qml qml/StudioPopupExit.qml qml/StudioMenu.qml qml/StudioMenuItem.qml
    qml/StudioMenuSeparator.qml qml/StudioScrollBar.qml qml/ThemeGallery.qml qml/ThemeSection.qml
    qml/SectionLabel.qml qml/ActionPalette.qml qml/TextCanvasEditor.qml qml/TextFontMenu.qml qml/ObjectTree.qml qml/LayerPanel.qml
    qml/CanvasContextMenu.qml qml/HoopPopover.qml qml/TransformHandles.qml qml/EditBar.qml qml/FilePanel.qml
    qml/Inspector.qml qml/ParamField.qml qml/ParamSection.qml qml/RecipeCatalog.qml
    qml/DockPanel.qml qml/DockPanelRegistry.qml
    qml/ViewPanel.qml qml/StitchScore.qml qml/AnalysisPanel.qml qml/ThreadPanel.qml
    qml/PreparePanel.qml qml/ImagePrepSection.qml qml/SegmentationSection.qml qml/SegmentationPalette.qml
    qml/RegionTools.qml qml/ThreadColorDialog.qml qml/AiSection.qml qml/CompanionPanel.qml qml/PreferencesDialog.qml
    qml/HelpDialog.qml qml/ModeChoiceDialog.qml qml/ShortcutsSheet.qml
    qml/SatinPanel.qml qml/FadeProperties.qml qml/FadeStylePreview.qml qml/BoundaryBlendPanel.qml qml/BoundaryBlendFrontiers.qml qml/PointEditPanel.qml qml/DigitizeHub.qml qml/CanvasToolRail.qml qml/ToolRail.qml qml/ToolRailCard.qml qml/ToolOptions.qml qml/ToolOverlay.qml qml/RealisticToggle.qml qml/HandlesOverlay.qml qml/NeedleOriginMarker.qml qml/FillCenterMarker.qml qml/PullPanel.qml qml/AppliquePanel.qml qml/FixPanel.qml qml/ScriptPanel.qml qml/StudioTextArea.qml qml/qmldir
    qml/spaces/SpaceHost.qml qml/spaces/ImageSpace.qml qml/spaces/SegmentationSpace.qml
    qml/spaces/VectorSpace.qml qml/spaces/PointsSpace.qml)
list(APPEND studio_qml_files qml/ProductionSheetDialog.qml)
list(APPEND studio_qml_files qml/spaces/vector/VectorShapePanel.qml)
list(APPEND studio_qml_files qml/spaces/vector/VectorQuickBar.qml)
# Les sous-composants d'un espace (qml/spaces/<x>/...) s'ajoutent ICI, une ligne par fichier.
list(APPEND studio_qml_files qml/spaces/simple/SimpleSpace.qml qml/spaces/simple/SimpleStartCard.qml
    qml/spaces/simple/SimpleCreatePanel.qml qml/spaces/simple/SimpleCreateAction.qml
    qml/spaces/simple/SimpleDesignPanel.qml qml/spaces/simple/SimpleShapeRow.qml
    qml/spaces/simple/SimpleSelectionPanel.qml qml/spaces/simple/SimpleHoopRow.qml
    qml/spaces/simple/SimpleCutPanel.qml qml/spaces/simple/SimpleColourPanel.qml
    qml/spaces/simple/SimplePlayer.qml)
list(APPEND studio_qml_files qml/spaces/image/ImageOpStack.qml qml/spaces/image/CompareCurtain.qml
    qml/spaces/image/CropOverlay.qml qml/spaces/image/ImageToolOverlay.qml
    qml/spaces/image/ImageSizeSection.qml qml/spaces/image/ImageLayerSelector.qml)
list(APPEND studio_qml_files qml/spaces/segmentation/SegmentationPanels.qml qml/spaces/segmentation/RegionLayerControls.qml
    qml/spaces/segmentation/RegionContextMenu.qml)
list(APPEND studio_qml_files
    qml/spaces/points/PointsToolRail.qml qml/spaces/points/PointsPanelBar.qml
    qml/spaces/points/SelectionBar.qml
    qml/spaces/points/PointsOptionsBar.qml qml/spaces/points/PointsObjectsPanel.qml)

add_executable(openstitch_v2_studio WIN32 main.cpp)
# Studio est l'application par défaut : openstitch.exe (la V1 devient openstitch-v1.exe).
set_target_properties(openstitch_v2_studio PROPERTIES OUTPUT_NAME openstitch)
target_link_libraries(openstitch_v2_studio PRIVATE openstitch::studio_ui openstitch::warnings)
set(studio_brand_dir "${PROJECT_SOURCE_DIR}/resources/brand/exports")
set(studio_startup_brand_files)
foreach(theme neo abysse marin clair)
    list(APPEND studio_startup_brand_files
        "${studio_brand_dir}/demarrage-embleme-${theme}.png"
        "${studio_brand_dir}/demarrage-fil-${theme}.png")
endforeach()
qt_add_resources(openstitch_studio_ui studio_brand PREFIX "/studio/brand"
    BASE "${studio_brand_dir}" FILES
        ${studio_startup_brand_files}
        "${studio_brand_dir}/icone-neo-16.png"
        "${studio_brand_dir}/icone-neo-24.png"
        "${studio_brand_dir}/icone-neo-32.png"
        "${studio_brand_dir}/icone-neo-48.png"
        "${studio_brand_dir}/icone-neo-64.png"
        "${studio_brand_dir}/icone-neo-128.png"
        "${studio_brand_dir}/icone-neo-256.png"
        "${studio_brand_dir}/icone-abysse-64.png"
        "${studio_brand_dir}/icone-marin-64.png"
        "${studio_brand_dir}/icone-clair-64.png"
        "${studio_brand_dir}/signature-horizontale-clair-512.png"
        "${studio_brand_dir}/signature-horizontale-sombre-512.png")
include(OpenStitchFonts)
if(OPENSTITCH_UI_FONT_FILES)
    qt_add_resources(openstitch_studio_ui studio_ui_fonts PREFIX "/studio/fonts"
        BASE "${CMAKE_BINARY_DIR}/ui-fonts" FILES ${OPENSTITCH_UI_FONT_FILES})
endif()
if(WIN32)
    enable_language(RC)
    configure_file(branding.rc.in branding.rc @ONLY)
    target_sources(openstitch_v2_studio PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/branding.rc")
endif()
# Le serveur MCP du pont est lance depuis le build voisin (companion_launcher) : il doit etre
# reconstruit avec le Studio, sinon un `openstitch-mcp` perime ignore les outils live recents.
if(TARGET openstitch-mcp)
    add_dependencies(openstitch_v2_studio openstitch-mcp)
endif()
qt_add_resources(openstitch_v2_studio studio_qml PREFIX "/studio" FILES ${studio_qml_files})
# SCRIPT-01 : bibliothèque standard Python à côté de openstitch.exe (<exe>/python/Lib).
openstitch_deploy_python(openstitch_v2_studio)
openstitch_deploy_msvc_runtime(openstitch_v2_studio)
openstitch_deploy_licenses(openstitch_v2_studio)

# Thèmes livrés à côté de l'exécutable (<exe>/themes) : données seulement, chargées sans
# compilation par le moteur de thèmes.
add_custom_command(TARGET openstitch_v2_studio POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/resources/themes"
        "$<TARGET_FILE_DIR:openstitch_v2_studio>/themes"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/resources/fonts"
        "$<TARGET_FILE_DIR:openstitch_v2_studio>/fonts"
    COMMENT "Copy builtin Studio themes and lettering fonts")
# Rendu photo (RENDER-PBR-01 lot D) : script de lancer de rayons à côté de l'exécutable
# (<exe>/tools/raytrace), lu par FileController::exportPhotoRender ; Mitsuba reste externe.
add_custom_command(TARGET openstitch_v2_studio POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/tools/raytrace"
        "$<TARGET_FILE_DIR:openstitch_v2_studio>/tools/raytrace"
    COMMENT "Copy photo render script")

if(WIN32 AND TARGET Qt6::windeployqt)
    add_custom_command(TARGET openstitch_v2_studio POST_BUILD
        COMMAND Qt6::windeployqt --no-translations --no-system-d3d-compiler
            --qmldir "${CMAKE_CURRENT_SOURCE_DIR}/qml" "$<TARGET_FILE:openstitch_v2_studio>"
        COMMENT "Deploy Qt Quick Studio runtime and QML imports")
endif()

# « Ouvrir Claude Code » pointe vers <dossier de openstitch.exe>/mcp/openstitch-mcp(.exe), comme
# l'installateur (packaging/windows/installer.iss). Sans cette copie, en build de développement, la
# commande copiée visait un fichier inexistant et le pont ne répondait jamais.
if(TARGET openstitch-mcp)
    add_dependencies(openstitch_v2_studio openstitch-mcp)
    # Windows : le dossier entier. vcpkg y a mis aussi les DLL dont dépendent les DLL (z, tiff,
    # jpeg...), que TARGET_RUNTIME_DLLS ignore ; sans elles, le serveur installé ne démarre pas.
    if(WIN32)
        set(mcp_copy copy_directory_if_different "$<TARGET_FILE_DIR:openstitch-mcp>")
    else()
        set(mcp_copy copy_if_different "$<TARGET_FILE:openstitch-mcp>")
    endif()
    add_custom_command(TARGET openstitch_v2_studio POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:openstitch_v2_studio>/mcp"
        COMMAND ${CMAKE_COMMAND} -E ${mcp_copy} "$<TARGET_FILE_DIR:openstitch_v2_studio>/mcp"
        COMMENT "Copie du serveur MCP et de ses DLL (mcp/) à côté de Studio")
endif()
