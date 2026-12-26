add_executable(test_segmentation
    test_segmentation.cpp test_stroke_split.cpp
    test_blend_zones.cpp
    test_color_merge.cpp
    test_region_growing.cpp
    test_fine_structures.cpp
    test_palette.cpp
)
target_link_libraries(test_segmentation
    PRIVATE openstitch::segmentation Catch2::Catch2WithMain openstitch::warnings)
catch_discover_tests(test_segmentation)
