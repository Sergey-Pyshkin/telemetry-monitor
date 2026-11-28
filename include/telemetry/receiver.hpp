#pragma once

#include "telemetry/protocol.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace telemetry {

struct Snapshot {
    std::optional<Sample> latest;
    std::uint64_t accepted = 0;
    std::uint64_t rejected = 0;
    std::uint64_t dropped = 0;
    std::string error;
};

class Receiver {
public:
    explicit Receiver(std::uint16_t port, std::string_view bind_address = "127.0.0.1");
    ~Receiver();

    Receiver(const Receiver&) = delete;
    Receiver& operator=(const Receiver&) = delete;

    std::uint16_t local_port() const noexcept;
    Snapshot snapshot() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace telemetry
