add_executable(openstitch-mcp main.cpp)
target_link_libraries(openstitch-mcp PRIVATE openstitch::mcp openstitch::warnings)
openstitch_deploy_msvc_runtime(openstitch-mcp)
