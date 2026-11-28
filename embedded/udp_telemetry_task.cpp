#include "udp_telemetry_task.hpp"

#include <cstddef>

#include "task.h"
#include "lwip/sockets.h"

namespace telemetry::embedded {
namespace {

char* append_unsigned(char* out, std::uint64_t value) noexcept
{
    char digits[20];  // The longest uint64_t has 20 decimal digits.
    char* digit = digits + sizeof(digits);
    do {
        *--digit = static_cast<char>('0' + value % 10);
        value /= 10;
    } while (value != 0);

    while (digit != digits + sizeof(digits)) {
        *out++ = *digit++;
    }
    return out;
}

char* append_thousandths(char* out, std::int32_t value) noexcept
{
    const auto wide_value = static_cast<std::int64_t>(value);
    if (wide_value < 0) {
        *out++ = '-';
    }
    const auto magnitude = static_cast<std::uint32_t>(wide_value < 0 ? -wide_value : wide_value);
    out = append_unsigned(out, magnitude / 1000);
    *out++ = '.';
    *out++ = static_cast<char>('0' + (magnitude / 100) % 10);
    *out++ = static_cast<char>('0' + (magnitude / 10) % 10);
    *out++ = static_cast<char>('0' + magnitude % 10);
    return out;
}

}  // namespace

SenderResult run_udp_telemetry(const SenderConfig& config) noexcept
{
    if (config.destination_ipv4 == nullptr || config.destination_port == 0 || config.period_ticks == 0 ||
        config.read_sensor == nullptr) {
        return SenderResult::invalid_config;
    }

    sockaddr_in destination{};
    destination.sin_len = static_cast<decltype(destination.sin_len)>(sizeof(destination));
    destination.sin_family = AF_INET;
    destination.sin_port = lwip_htons(config.destination_port);
    if (lwip_inet_pton(AF_INET, config.destination_ipv4, &destination.sin_addr) != 1) {
        return SenderResult::invalid_config;
    }

    const int descriptor = lwip_socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (descriptor < 0) {
        return SenderResult::socket_open_failed;
    }

    constexpr std::uint64_t ticks_per_second = configTICK_RATE_HZ;
    TickType_t next_wake = xTaskGetTickCount();
    TickType_t previous_tick = next_wake;
    std::uint64_t elapsed_ticks = 0;
    std::uint32_t sequence = 0;

    while (config.should_stop == nullptr || !config.should_stop(config.context)) {
        const TickType_t current_tick = xTaskGetTickCount();
        elapsed_ticks += static_cast<TickType_t>(current_tick - previous_tick);
        previous_tick = current_tick;

        SensorReading reading{};
        if (config.read_sensor(reading, config.context)) {
            const std::uint64_t uptime_ms = (elapsed_ticks / ticks_per_second) * 1000 +
                                            (elapsed_ticks % ticks_per_second) * 1000 / ticks_per_second;

            // The prefix, delimiters and widest possible fields take at most 62 bytes.
            char packet[64] = "TLM1,";
            char* end = append_unsigned(packet + 5, sequence);
            *end++ = ',';
            end = append_unsigned(end, uptime_ms);
            *end++ = ',';
            end = append_thousandths(end, reading.temperature_millicelsius);
            *end++ = ',';
            end = append_thousandths(end, reading.voltage_millivolts);

            const auto length = static_cast<std::size_t>(end - packet);
            const auto sent = lwip_sendto(descriptor, packet, length, 0,
                                          reinterpret_cast<const sockaddr*>(&destination),
                                          static_cast<socklen_t>(sizeof(destination)));
            if ((sent < 0 || static_cast<std::size_t>(sent) != length) && config.on_send_failure != nullptr) {
                config.on_send_failure(config.context);
            }
        }

        ++sequence;
        vTaskDelayUntil(&next_wake, config.period_ticks);
    }

    lwip_close(descriptor);
    return SenderResult::stopped;
}

}  // namespace telemetry::embedded
