#include "telemetry/protocol.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <stdexcept>
#include <system_error>

namespace telemetry {
namespace {

constexpr std::string_view prefix = "TLM1,";

template <class Number>
void append_number(std::string& payload, Number value) {
    char buffer[64];
    const auto [end, error] = std::to_chars(buffer, buffer + sizeof(buffer), value);
    if (error != std::errc{}) {
        throw std::runtime_error("Cannot format a telemetry value");
    }
    payload.append(buffer, end);
}

template <class Number>
bool parse_number(std::string_view field, Number& value) noexcept {
    if (field.empty()) {
        return false;
    }
    const auto last = field.data() + field.size();
    const auto [end, error] = std::from_chars(field.data(), last, value);
    return error == std::errc{} && end == last;
}

}  // namespace

std::string encode_sample(const Sample& sample) {
    if (!std::isfinite(sample.temperature_c) || !std::isfinite(sample.voltage_v)) {
        throw std::invalid_argument("Telemetry measurements must be finite");
    }

    std::string payload(prefix);
    payload.reserve(80);
    append_number(payload, sample.sequence);
    payload.push_back(',');
    append_number(payload, sample.uptime_ms);
    payload.push_back(',');
    append_number(payload, sample.temperature_c);
    payload.push_back(',');
    append_number(payload, sample.voltage_v);
    return payload;
}

std::optional<Sample> decode_sample(std::string_view payload) noexcept {
    if (payload.size() > max_payload_size || !payload.starts_with(prefix)) {
        return std::nullopt;
    }
    payload.remove_prefix(prefix.size());

    std::array<std::string_view, 4> fields;
    for (std::size_t index = 0; index + 1 < fields.size(); ++index) {
        const auto delimiter = payload.find(',');
        if (delimiter == std::string_view::npos) {
            return std::nullopt;
        }
        fields[index] = payload.substr(0, delimiter);
        payload.remove_prefix(delimiter + 1);
    }
    fields.back() = payload;

    Sample sample;
    if (!parse_number(fields[0], sample.sequence) ||
        !parse_number(fields[1], sample.uptime_ms) ||
        !parse_number(fields[2], sample.temperature_c) ||
        !parse_number(fields[3], sample.voltage_v) ||
        !std::isfinite(sample.temperature_c) || !std::isfinite(sample.voltage_v)) {
        return std::nullopt;
    }
    return sample;
}

}  // namespace telemetry
