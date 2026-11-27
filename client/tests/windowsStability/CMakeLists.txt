cmake_minimum_required(VERSION 3.25)
project(WindowsStabilityTests LANGUAGES CXX)

enable_testing()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 REQUIRED COMPONENTS Core Network Test Core5Compat)

get_filename_component(CLIENT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
add_subdirectory("${CLIENT_DIR}/tests/recovery" "${CMAKE_CURRENT_BINARY_DIR}/recovery")

add_library(stability_daemon_support STATIC
    "${CLIENT_DIR}/daemon/daemon.cpp"
    "${CLIENT_DIR}/daemon/daemon.h"
    "${CLIENT_DIR}/daemon/wireguardutils.h"
    "${CLIENT_DIR}/daemon/interfaceconfig.cpp"
    "${CLIENT_DIR}/daemon/interfaceconfig.h"
    "${CLIENT_DIR}/daemon/dnsutils.h"
    "${CLIENT_DIR}/daemon/iputils.h"
    "${CLIENT_DIR}/mozilla/shared/ipaddress.cpp"
    "${CLIENT_DIR}/mozilla/shared/ipaddress.h"
)
target_include_directories(stability_daemon_support PUBLIC
    "${CLIENT_DIR}/daemon" "${CLIENT_DIR}/mozilla/shared"
)
target_link_libraries(stability_daemon_support PUBLIC connection_recovery_support Qt6::Core Qt6::Network)

add_executable(test_wireguard_connection_monitor "${CLIENT_DIR}/tests/testWireguardConnectionMonitor.cpp")
target_include_directories(test_wireguard_connection_monitor PRIVATE "${CLIENT_DIR}")
target_link_libraries(test_wireguard_connection_monitor PRIVATE Qt6::Test)
add_test(NAME WireguardConnectionMonitorTest COMMAND test_wireguard_connection_monitor)

add_executable(test_daemon_connection_recovery "${CLIENT_DIR}/tests/testDaemonConnectionRecovery.cpp")
target_link_libraries(test_daemon_connection_recovery PRIVATE stability_daemon_support Qt6::Test)
add_test(NAME DaemonConnectionRecoveryTest COMMAND test_daemon_connection_recovery)

if(WIN32)
    add_executable(test_windows_route_monitor_mock
        testWindowsRouteMonitor.cpp
        "${CLIENT_DIR}/platforms/windows/daemon/windowsroutemonitor.cpp"
        "${CLIENT_DIR}/platforms/windows/daemon/windowsroutemonitor.h"
    )
    target_compile_definitions(test_windows_route_monitor_mock PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(test_windows_route_monitor_mock PRIVATE stability_daemon_support Qt6::Test ws2_32)
    add_test(NAME WindowsRouteMonitorMockTest COMMAND test_windows_route_monitor_mock)

    add_library(windows_backend_compile OBJECT
        "${CLIENT_DIR}/platforms/windows/daemon/wireguardutilswindows.cpp"
        "${CLIENT_DIR}/platforms/windows/daemon/windowstunnelservice.cpp"
    )
    target_compile_definitions(windows_backend_compile PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(windows_backend_compile PRIVATE stability_daemon_support)
endif()
