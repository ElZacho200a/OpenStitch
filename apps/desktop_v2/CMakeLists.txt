# OpenStitch Desktop V2 (docs/desktop-v2/). Coexiste avec apps/desktop jusqu'à la parité
# fonctionnelle démontrée (docs/desktop-v2/06-plan-migration.md).
#
# `core` : couche Qt-FREE (session documentaire, sélection, tâches, registre d'outils, chaîne de
# numérisation). Construite et testée partout, y compris en CI `linux-core` : c'est la garantie que
# la logique de l'application ne dépend d'aucun widget.
add_library(openstitch_desktop_v2_core STATIC
    core/selection_model.cpp
    core/satin_dir_bars.cpp
    core/task_manager.cpp
    core/document_session.cpp
    core/tool_registry.cpp
    core/usage_log.cpp
    core/digitize_pipeline.cpp
    core/preview_service.cpp
    core/object_labels.cpp
    core/hit_index.cpp
    core/inspector_model.cpp
    core/command_catalog.cpp
    core/context_commands.cpp
    core/spool_rail.cpp
    core/scrub.cpp
    core/radial_menu.cpp
    core/shape_batch.cpp
    core/warp_brush.cpp
    core/shape_resolver.cpp
    core/paint_bucket.cpp
    core/transform_batch.cpp
    core/edit_batch.cpp
    core/lasso_select.cpp
    core/diagnostics_service.cpp
    core/fix_service.cpp
    core/live_companion.cpp
    core/fade_axis.cpp
    core/path_optimizer.cpp
    core/fabric_risk.cpp
    core/segmentation_preview.cpp
    core/colour_plan_draft.cpp
    core/ai_segmentation_service.cpp
    core/snap.cpp
    core/region_edit.cpp
    core/pen_shape.cpp
    core/node_edit.cpp
    core/density_service.cpp
    core/param_spec.cpp
    core/action_catalog.cpp
    core/view_tools.cpp
    core/document_services.cpp
    core/thread_plan.cpp
    core/workflow_guide.cpp
    core/stage_status.cpp
    core/fade_service.cpp
    core/image_fade.cpp
    core/workspace_state.cpp
    core/arrange_batch.cpp
    core/image_prep.cpp
    core/production_sheet.cpp
    core/satin_column.cpp
    core/pull_calibration.cpp
    core/export_settings.cpp
    core/hoop_store.cpp
    core/thread_palette_service.cpp
    core/preferences.cpp
    core/theme_schema.cpp
    core/theme_package.cpp
    core/theme_library.cpp
    core/render_settings.cpp
    core/file_io.cpp
    core/direction_guides.cpp
    core/display_filters.cpp
    core/simulation_nav.cpp
    core/point_edit.cpp
    core/source_image_tools.cpp
    core/studio_scene.cpp
)
add_library(openstitch::desktop_v2_core ALIAS openstitch_desktop_v2_core)
target_include_directories(openstitch_desktop_v2_core PUBLIC core)
# Police de développement : repli de l'action « Ajouter du texte » quand rien d'autre n'est trouvé.
target_compile_definitions(openstitch_desktop_v2_core PRIVATE
    OPENSTITCH_DEFAULT_FONT="${PROJECT_SOURCE_DIR}/resources/fonts/VeraBd.ttf")
target_link_libraries(openstitch_desktop_v2_core
    PUBLIC openstitch::core openstitch::document openstitch::commands openstitch::project_ops
           openstitch::stitch openstitch::stitch_generation openstitch::stitch_render openstitch::formats openstitch::image
           openstitch::mcp openstitch::optimization openstitch::stitch_analysis openstitch::autodigitize openstitch::segmentation openstitch::stipple openstitch::project_io
           openstitch::ai_segmentation
    PRIVATE openstitch::warnings)
# Moteur de thèmes (core/theme_*) : JSON lu derrière une API sans type tiers.
find_package(nlohmann_json CONFIG REQUIRED)
target_link_libraries(openstitch_desktop_v2_core PRIVATE nlohmann_json::nlohmann_json)

# Interface Qt Widgets. Désactivée avec OPENSTITCH_BUILD_DESKTOP=OFF (CI linux-core) ou sans Qt6.
if(NOT OPENSTITCH_BUILD_DESKTOP)
    return()
endif()

# Le pont MCP live est partagé par les interfaces Widgets et Qt Quick. Le compiler dans chaque
# bibliothèque duplique son Q_OBJECT/MOC dès qu'un exécutable lie les deux interfaces (par exemple
# openstitch-studio-bench), ce que MSVC refuse avec LNK2005/LNK1169.
find_package(Qt6 COMPONENTS Network QUIET)
if(NOT TARGET Qt6::Network)
    return()
endif()
set(CMAKE_AUTOMOC ON)
add_library(openstitch_desktop_v2_live STATIC
    live/live_server.cpp
    live/live_server.hpp
)
add_library(openstitch::desktop_v2_live ALIAS openstitch_desktop_v2_live)
target_include_directories(openstitch_desktop_v2_live PUBLIC live)
target_link_libraries(openstitch_desktop_v2_live
    PUBLIC Qt6::Network openstitch::mcp
    PRIVATE openstitch::warnings)

if(OPENSTITCH_BUILD_STUDIO)
    add_subdirectory(studio)
endif()
