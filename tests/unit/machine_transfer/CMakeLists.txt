add_executable(test_machine_transfer
    test_transfer_state.cpp
)
target_link_libraries(test_machine_transfer
    PRIVATE openstitch::machine_transfer Catch2::Catch2WithMain openstitch::warnings)
catch_discover_tests(test_machine_transfer)
