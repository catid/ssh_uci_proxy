cmake_minimum_required(VERSION 3.16)
project(lc0_ssh_bridge LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# vcpkg packages
find_package(libssh CONFIG REQUIRED)              # uses share/libssh/libssh-config.cmake
find_package(nlohmann_json CONFIG REQUIRED)

add_executable(lc0_ssh_bridge src/main.cpp)

# Link to whatever target the port exports
if (TARGET ssh)
  target_link_libraries(lc0_ssh_bridge PRIVATE ssh nlohmann_json::nlohmann_json)
elseif (TARGET libssh::libssh)
  target_link_libraries(lc0_ssh_bridge PRIVATE libssh::libssh nlohmann_json::nlohmann_json)
else()
  message(FATAL_ERROR "libssh target not found (expected 'ssh' or 'libssh::libssh').")
endif()

add_executable(lc0_ssh_bridge_tests tests/normalize_tests.cpp)
add_dependencies(lc0_ssh_bridge_tests lc0_ssh_bridge)

if (WIN32)
  target_link_options(lc0_ssh_bridge PRIVATE /SUBSYSTEM:CONSOLE)
  # If you hit unresolved winsock symbols, uncomment:
  # target_link_libraries(lc0_ssh_bridge PRIVATE ws2_32)
endif()
