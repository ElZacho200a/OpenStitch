find_package(fmt CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)
find_package(Threads REQUIRED)

add_library(openstitch_core
    src/log.cpp
    src/atomic_file.cpp
    src/parse_number.cpp
)
add_library(openstitch::core ALIAS openstitch_core)

target_include_directories(openstitch_core PUBLIC include)
target_link_libraries(openstitch_core
    PUBLIC fmt::fmt spdlog::spdlog Threads::Threads
    PRIVATE openstitch::warnings
)
