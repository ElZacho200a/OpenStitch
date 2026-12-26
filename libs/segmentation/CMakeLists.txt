find_package(OpenCV CONFIG REQUIRED COMPONENTS core imgproc)

add_library(openstitch_segmentation
    src/segmentation.cpp
    src/fine_structures.cpp
    src/color_merge.cpp
    src/region_growing.cpp
    src/blend_zones.cpp
    src/palette.cpp
    src/stroke_split.cpp
)
add_library(openstitch::segmentation ALIAS openstitch_segmentation)

target_include_directories(openstitch_segmentation PUBLIC include)
# OpenCV en PRIVATE : aucun type OpenCV ne sort de cette bibliothèque (ADR-006).
target_link_libraries(openstitch_segmentation
    PUBLIC openstitch::core openstitch::image
    PRIVATE opencv_core opencv_imgproc openstitch::thread_palette openstitch::warnings
)
