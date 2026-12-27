find_package(CLI11 CONFIG REQUIRED)

add_executable(openstitch-cli
    main.cpp
    project_cmd.cpp
    ai_cmd.cpp
)
if(MSVC)
    target_sources(openstitch-cli PRIVATE utf8.manifest)
endif()
target_link_libraries(openstitch-cli
    PRIVATE CLI11::CLI11 openstitch::core openstitch::image openstitch::formats
            openstitch::stitch openstitch::geometry openstitch::stitch_generation
            openstitch::auto_satin openstitch::stitch_render
            openstitch::segmentation openstitch::project_io openstitch::autodigitize openstitch::stitch_analysis openstitch::project_ops openstitch::ai_segmentation
            openstitch::warnings
)

# SCRIPT-01 : `project script` seulement si CPython embarqué est disponible (Windows).
if(TARGET openstitch_scripting)
    target_link_libraries(openstitch-cli PRIVATE openstitch::scripting)
    target_compile_definitions(openstitch-cli PRIVATE OPENSTITCH_HAS_SCRIPTING)
    openstitch_deploy_python(openstitch-cli)
endif()

openstitch_deploy_msvc_runtime(openstitch-cli)
