#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace telemetry {

inline constexpr std::size_t max_payload_size = 256;

struct Sample {
    std::uint32_t sequence = 0;
    std::uint64_t uptime_ms = 0;
    double temperature_c = 0.0;
    double voltage_v = 0.0;
};

std::string encode_sample(const Sample& sample);
std::optional<Sample> decode_sample(std::string_view payload) noexcept;

}  // namespace telemetry
