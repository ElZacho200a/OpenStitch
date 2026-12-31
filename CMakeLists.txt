cmake_minimum_required(VERSION 3.27)

project(OpenStitchStudio
    VERSION 1.0.0
    DESCRIPTION "Logiciel libre de numérisation pour broderie machine"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(OPENSTITCH_BUILD_DESKTOP "Build the Qt desktop application" ON)
option(OPENSTITCH_BUILD_STUDIO "Build OpenStitch Studio, the default Qt Quick application (openstitch.exe)" ON)
option(OPENSTITCH_BUILD_LEGACY_V1 "Also build the legacy Qt Widgets V1 application (apps/desktop, openstitch-v1.exe)" OFF)
option(OPENSTITCH_BUILD_TESTS "Build unit tests" ON)

if(NOT MSVC)
    # Déterminisme entre processeurs : sur ARM, le compilateur fusionnerait « a * b + c » en une
    # opération (FMA) dont l'arrondi diffère de x86-64, donc les points cousus aussi.
    add_compile_options(-ffp-contract=off)
endif()
if(APPLE)
    # std::jthread / std::stop_token : derrière une option dans certaines libc++ d'Apple.
    include(CheckCXXSourceCompiles)
    check_cxx_source_compiles(
        "#include <thread>\n#include <stop_token>\nint main() { std::jthread t([](std::stop_token) {}); }"
        OPENSTITCH_HAS_JTHREAD)
    if(NOT OPENSTITCH_HAS_JTHREAD)
        add_compile_options(-fexperimental-library)
        add_link_options(-fexperimental-library)
    endif()
endif()

# Cible d'interface portant les options de warnings communes.
# Liée en PRIVATE par chaque cible du projet (jamais par third_party).
add_library(openstitch_warnings INTERFACE)
add_library(openstitch::warnings ALIAS openstitch_warnings)
if(MSVC)
    target_compile_options(openstitch_warnings INTERFACE /W4 /permissive- /utf-8)
    # CRT « non sûr » (sscanf, getenv, fopen) : code portable, sans variantes _s propres à MSVC.
    target_compile_definitions(openstitch_warnings INTERFACE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(openstitch_warnings INTERFACE -Wall -Wextra -Wconversion)
endif()

if(OPENSTITCH_BUILD_TESTS)
    enable_testing()
    find_package(Catch2 3 CONFIG REQUIRED)
    include(Catch)
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(OpenStitchBuildOpt)
include(OpenStitchRuntime)

add_subdirectory(libs/core)
add_subdirectory(libs/geometry)
add_subdirectory(libs/thread_palette)
add_subdirectory(libs/image)
add_subdirectory(libs/segmentation)
add_subdirectory(libs/ai_segmentation)
add_subdirectory(libs/vectorization)
add_subdirectory(libs/document)
add_subdirectory(libs/stitch)
add_subdirectory(libs/stitch_render)
add_subdirectory(libs/stitch_generation)
add_subdirectory(libs/formats)
add_subdirectory(libs/stitch_analysis)
add_subdirectory(libs/optimization)
add_subdirectory(libs/auto_satin)
add_subdirectory(libs/lettering)
add_subdirectory(libs/stipple)
add_subdirectory(libs/machine_transfer)
add_subdirectory(libs/autodigitize)
add_subdirectory(libs/project_io)
add_subdirectory(libs/commands)
add_subdirectory(libs/project_ops)
# SCRIPT-01 : script Python sur la sélection (CPython embarqué via pybind11 ; hors Windows,
# fonctionnalité vcpkg `scripting`). Absent = lib non compilée, commande CLI et panneau Studio masqués.
include(OpenStitchPython)
if(OPENSTITCH_WITH_PYTHON)
    add_subdirectory(libs/scripting)
endif()
add_subdirectory(libs/mcp)
add_subdirectory(libs/agent)
# BUILD-OPT-01.6 : PCH/Unity opt-in (no-op par defaut).
openstitch_apply_build_opt(openstitch_geometry openstitch_stitch_generation openstitch_stitch_analysis
    ${OPENSTITCH_UNITY_TARGETS})

add_subdirectory(apps/cli)
add_subdirectory(apps/mcp)
add_subdirectory(apps/companion)
add_subdirectory(apps/shell_thumbnails)
add_subdirectory(apps/desktop_v2)

if(OPENSTITCH_BUILD_DESKTOP AND OPENSTITCH_BUILD_LEGACY_V1)
    add_subdirectory(apps/desktop)
endif()

if(OPENSTITCH_BUILD_TESTS)
    add_subdirectory(tests)
endif()
