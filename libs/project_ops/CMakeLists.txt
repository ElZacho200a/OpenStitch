find_package(nlohmann_json CONFIG REQUIRED)

# Interface de programmation du moteur pour la CLI (humain, script, agent IA) :
# fabrique de projets, inspection JSON, opérations/lots transactionnels, contrôle
# qualité, service auto-satin. Qt-free ; aucun algorithme n'est réimplémenté ici,
# tout passe par les libs existantes (commands, autodigitize, stitch_analysis…).
# JSON encapsulé : n'apparaît jamais dans l'API publique (std::string en entrée/sortie).
add_library(openstitch_project_ops
    src/factory.cpp
    src/inspect.cpp
    src/json_common.cpp
    src/project_file.cpp
    src/report.cpp
    src/operations.cpp
    src/op_params.cpp
    src/op_geometry.cpp
    src/op_import.cpp
    src/op_semantic.cpp
    src/op_group.cpp
    src/op_blend.cpp
    src/op_convert.cpp
    src/op_cleanup.cpp
    src/op_steps.cpp
    src/semantic.cpp
    src/auto_satin_service.cpp
    src/satin_choice.cpp
    src/satin_fallback.cpp
    src/solo_sewing.cpp
    src/quality.cpp
    src/render.cpp
    src/recipe_swatch.cpp
    src/thread_model.cpp
    src/analysis.cpp
    src/fabric_risk.cpp
    src/fabric_deformation.cpp
    src/color_registration.cpp
    src/sweep.cpp
    src/debug_dump.cpp
    src/gradient_fill.cpp
    src/boundary_blend.cpp
    src/boundary_blend_proposals.cpp
    src/live_bridge.cpp
    src/settings_profile.cpp
    src/applique_cut.cpp
    src/embroidery_fonts.cpp
    src/font_import.cpp
    src/satin_dir_guides.cpp
    src/speed_plan.cpp
)
add_library(openstitch::project_ops ALIAS openstitch_project_ops)

target_include_directories(openstitch_project_ops PUBLIC include)
target_link_libraries(openstitch_project_ops
    PUBLIC openstitch::core openstitch::document openstitch::commands
           openstitch::project_io openstitch::stitch_analysis
    PRIVATE nlohmann_json::nlohmann_json openstitch::image openstitch::segmentation
            openstitch::autodigitize openstitch::vectorization openstitch::stitch_generation openstitch::auto_satin
            openstitch::optimization openstitch::lettering openstitch::formats openstitch::stitch
            openstitch::geometry openstitch::thread_palette openstitch::stitch_render
            openstitch::warnings
)
