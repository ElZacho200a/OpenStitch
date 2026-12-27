add_executable(test_auto_satin
    test_pipeline.cpp
    test_graph_prune.cpp
    test_skeleton_equivalence.cpp
    test_skeleton_satin.cpp
    test_skeleton_satin_generation.cpp
    test_satin_strategy.cpp
    test_parallel_sweep.cpp
    test_branch_split.cpp
    test_column_ends.cpp
    test_guided_satin.cpp
    test_directional_satin.cpp
    test_edge_pairing.cpp
    test_medial_axis.cpp
    test_axis_quality.cpp
    test_orientation_solver.cpp
)
target_link_libraries(test_auto_satin
    PRIVATE openstitch::auto_satin openstitch::stitch_generation
            Catch2::Catch2WithMain openstitch::warnings)
# Les tests du moteur par squelette incluent des en-têtes internes (chord, axis, orientation).
target_include_directories(test_auto_satin PRIVATE ${CMAKE_SOURCE_DIR}/libs/auto_satin/src)
catch_discover_tests(test_auto_satin)
