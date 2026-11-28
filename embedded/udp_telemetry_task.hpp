#pragma once

#include "FreeRTOS.h"

#include <cstdint>

namespace telemetry::embedded {

struct SensorReading {
    std::int32_t temperature_millicelsius;
    std::int32_t voltage_millivolts;
};

struct SenderConfig {
    const char* destination_ipv4;
    std::uint16_t destination_port;
    TickType_t period_ticks;
    bool (*read_sensor)(SensorReading& reading, void* context) noexcept;
    void* context = nullptr;
    bool (*should_stop)(void* context) noexcept = nullptr;
    void (*on_send_failure)(void* context) noexcept = nullptr;
};

enum class SenderResult { stopped, invalid_config, socket_open_failed };

// Run from a FreeRTOS task after the lwIP thread and IPv4 interface are ready.
// Keep the configuration and callback context alive until this call returns.
SenderResult run_udp_telemetry(const SenderConfig& config) noexcept;

}  // namespace telemetry::embedded
