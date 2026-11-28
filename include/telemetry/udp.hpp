#pragma once

#include "telemetry/protocol.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <string_view>

namespace telemetry {

class UdpSender {
public:
    UdpSender(std::string_view host, std::uint16_t port);
    ~UdpSender();

    UdpSender(const UdpSender&) = delete;
    UdpSender& operator=(const UdpSender&) = delete;

    void send(std::string_view message) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

namespace detail {

struct Endpoint {
    std::uint32_t address = 0;
    std::uint16_t port = 0;

    bool operator==(const Endpoint&) const = default;
};

struct Datagram {
    // One extra byte separates an oversized datagram from a valid maximum-size one.
    std::array<char, max_payload_size + 1> buffer;
    std::size_t size = 0;
    Endpoint source;
};

class UdpListener {
public:
    UdpListener(std::uint16_t port, std::string_view bind_address);
    ~UdpListener();

    UdpListener(const UdpListener&) = delete;
    UdpListener& operator=(const UdpListener&) = delete;

    std::uint16_t local_port() const noexcept;
    bool receive(Datagram& datagram) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace detail
}  // namespace telemetry
