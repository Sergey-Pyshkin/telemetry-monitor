cmake_minimum_required(VERSION 3.21)

project(TelemetryMonitor VERSION 1.0 LANGUAGES CXX)

option(TELEMETRY_BUILD_GUI "Build the Qt Widgets desktop monitor" ON)

set(CMAKE_CXX_EXTENSIONS OFF)
find_package(Threads REQUIRED)

function(telemetry_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /utf-8)
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

add_library(telemetry_core STATIC
    src/protocol.cpp
    src/receiver.cpp
    src/udp.cpp
)
target_compile_features(telemetry_core PUBLIC cxx_std_20)
target_include_directories(telemetry_core PUBLIC include)
target_link_libraries(telemetry_core PRIVATE Threads::Threads)
if(WIN32)
    target_link_libraries(telemetry_core PRIVATE ws2_32)
endif()
telemetry_warnings(telemetry_core)

add_executable(telemetry_simulator apps/simulator.cpp)
target_link_libraries(telemetry_simulator PRIVATE telemetry_core)
telemetry_warnings(telemetry_simulator)

if(TELEMETRY_BUILD_GUI)
    find_package(Qt6 6.2 REQUIRED COMPONENTS Widgets)
    qt_add_executable(telemetry_monitor WIN32 apps/monitor.cpp)
    target_link_libraries(telemetry_monitor PRIVATE Qt6::Widgets telemetry_core)
    telemetry_warnings(telemetry_monitor)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(telemetry_tests tests/telemetry_tests.cpp)
    target_link_libraries(telemetry_tests PRIVATE telemetry_core)
    telemetry_warnings(telemetry_tests)
    add_test(NAME telemetry_protocol_and_loopback COMMAND telemetry_tests)
    set_tests_properties(telemetry_protocol_and_loopback PROPERTIES TIMEOUT 15)
endif()
