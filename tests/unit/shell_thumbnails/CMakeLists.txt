add_executable(test_shell_thumbnails test_thumbnail.cpp)
target_link_libraries(test_shell_thumbnails
    PRIVATE openstitch::thumbnail_render openstitch::project_io openstitch::formats
            openstitch::stitch Catch2::Catch2WithMain openstitch::warnings)
if(TARGET openstitch_thumbnails)
    target_sources(test_shell_thumbnails PRIVATE test_thumbnail_dll.cpp)
    target_link_libraries(test_shell_thumbnails PRIVATE openstitch::image shlwapi ole32 gdi32)
    target_compile_definitions(test_shell_thumbnails
        PRIVATE NOMINMAX "OPENSTITCH_THUMBNAIL_DLL=L\"$<TARGET_FILE:openstitch_thumbnails>\"")
    add_dependencies(test_shell_thumbnails openstitch_thumbnails)
endif()
catch_discover_tests(test_shell_thumbnails)
