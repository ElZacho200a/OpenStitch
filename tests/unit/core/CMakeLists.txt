add_executable(test_core
    test_units.cpp
    test_ids.cpp
    test_parallel.cpp
    test_task_control.cpp
    test_atomic_file.cpp
    test_log_file.cpp
    test_parse_number.cpp
)
target_link_libraries(test_core PRIVATE openstitch::core Catch2::Catch2WithMain openstitch::warnings)
catch_discover_tests(test_core)
