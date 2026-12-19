add_library(openstitch_machine_transfer
    src/transfer_state.cpp
)
add_library(openstitch::machine_transfer ALIAS openstitch_machine_transfer)

target_include_directories(openstitch_machine_transfer PUBLIC include)
target_link_libraries(openstitch_machine_transfer
    PUBLIC openstitch::core
    PRIVATE openstitch::warnings
)
