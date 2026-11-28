#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "telemetry/udp.hpp"

#include <stdexcept>
#include <string>
#include <system_error>

namespace telemetry {
namespace {

constexpr int receive_timeout_ms = 100;
constexpr std::size_t max_ipv4_udp_payload = 65507;

#ifdef _WIN32
using NativeSocket = SOCKET;
using AddressLength = int;
constexpr NativeSocket invalid_socket = INVALID_SOCKET;

int socket_error() noexcept { return WSAGetLastError(); }
bool interrupted(int error) noexcept { return error == WSAEINTR; }

class SocketRuntime {
public:
    SocketRuntime() {
        WSADATA data{};
        const int error = WSAStartup(MAKEWORD(2, 2), &data);
        if (error != 0) {
            throw std::system_error(error, std::system_category(), "WSAStartup");
        }
    }

    ~SocketRuntime() { WSACleanup(); }

    SocketRuntime(const SocketRuntime&) = delete;
    SocketRuntime& operator=(const SocketRuntime&) = delete;
};
#else
using NativeSocket = int;
using AddressLength = socklen_t;
constexpr NativeSocket invalid_socket = -1;

int socket_error() noexcept { return errno; }
bool interrupted(int error) noexcept { return error == EINTR; }

struct SocketRuntime {};
#endif

class Socket {
public:
    Socket() : handle_(::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP)) {
        if (handle_ == invalid_socket) {
            throw std::system_error(socket_error(), std::system_category(), "socket");
        }
    }

    ~Socket() {
#ifdef _WIN32
        closesocket(handle_);
#else
        ::close(handle_);
#endif
    }

    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    NativeSocket get() const noexcept { return handle_; }

private:
    NativeSocket handle_;
};

bool wait_for_datagram(NativeSocket socket) {
#ifdef _WIN32
    fd_set read_fds;
    FD_ZERO(&read_fds);
    FD_SET(socket, &read_fds);
    timeval timeout{0, receive_timeout_ms * 1000L};
    const int ready = ::select(0, &read_fds, nullptr, nullptr, &timeout);
    constexpr auto operation = "select";
#else
    pollfd descriptor{socket, POLLIN, 0};
    const int ready = ::poll(&descriptor, 1, receive_timeout_ms);
    constexpr auto operation = "poll";
    if (ready > 0 && (descriptor.revents & POLLIN) == 0) {
        throw std::runtime_error("poll returned an error on the UDP socket");
    }
#endif
    if (ready < 0) {
        const int error = socket_error();
        if (!interrupted(error)) {
            throw std::system_error(error, std::system_category(), operation);
        }
    }
    return ready > 0;
}

sockaddr_in resolve_destination(std::string_view host, std::uint16_t port) {
    if (host.empty() || host.find('\0') != std::string_view::npos || port == 0) {
        throw std::invalid_argument("A destination host and nonzero UDP port are required");
    }

    const std::string host_name(host);
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    hints.ai_protocol = IPPROTO_UDP;
    addrinfo* results = nullptr;
    const int error = getaddrinfo(host_name.c_str(), nullptr, &hints, &results);
    if (error != 0) {
        throw std::runtime_error("Cannot resolve IPv4 host '" + host_name +
                                 "' (getaddrinfo error " + std::to_string(error) + ")");
    }

    const std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> addresses(results, freeaddrinfo);
    if (!addresses || addresses->ai_addr == nullptr ||
        static_cast<std::size_t>(addresses->ai_addrlen) < sizeof(sockaddr_in)) {
        throw std::runtime_error("No IPv4 address found for '" + host_name + "'");
    }
    sockaddr_in address = *reinterpret_cast<const sockaddr_in*>(addresses->ai_addr);
    address.sin_port = htons(port);
    return address;
}

std::uint16_t bind_listener(NativeSocket socket, std::string_view bind_address, std::uint16_t port) {
    const std::string bind_ip(bind_address);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    if (bind_address.find('\0') != std::string_view::npos ||
        ::inet_pton(AF_INET, bind_ip.c_str(), &address.sin_addr) != 1) {
        throw std::invalid_argument("Expected an IPv4 bind address in dotted decimal form");
    }

    const auto address_size = static_cast<AddressLength>(sizeof(address));
    if (::bind(socket, reinterpret_cast<const sockaddr*>(&address), address_size) != 0) {
        const int error = socket_error();
        throw std::system_error(error, std::system_category(),
                                "bind " + bind_ip + ":" + std::to_string(port));
    }

    AddressLength bound_size = address_size;
    if (::getsockname(socket, reinterpret_cast<sockaddr*>(&address), &bound_size) != 0) {
        throw std::system_error(socket_error(), std::system_category(), "getsockname");
    }
    return ntohs(address.sin_port);
}

}  // namespace

struct UdpSender::Impl {
    Impl(std::string_view host, std::uint16_t port) : destination(resolve_destination(host, port)) {}

    SocketRuntime runtime;
    Socket socket;
    sockaddr_in destination;
};

UdpSender::UdpSender(std::string_view host, std::uint16_t port)
    : impl_(std::make_unique<Impl>(host, port)) {}

UdpSender::~UdpSender() = default;

void UdpSender::send(std::string_view message) const {
    if (message.size() > max_ipv4_udp_payload) {
        throw std::invalid_argument("Message exceeds the maximum IPv4 UDP payload size");
    }
    const char* data = message.empty() ? "" : message.data();
#ifdef _WIN32
    const auto length = static_cast<int>(message.size());
#else
    const auto length = message.size();
#endif
    const auto* address = reinterpret_cast<const sockaddr*>(&impl_->destination);
    const auto address_size = static_cast<AddressLength>(sizeof(impl_->destination));
    const auto sent = ::sendto(impl_->socket.get(), data, length, 0, address, address_size);
    if (sent < 0) {
        throw std::system_error(socket_error(), std::system_category(), "sendto");
    }
    if (static_cast<std::size_t>(sent) != message.size()) {
        throw std::runtime_error("sendto did not send a complete UDP datagram");
    }
}

namespace detail {

struct UdpListener::Impl {
    Impl(std::uint16_t port, std::string_view bind_address)
        : port(bind_listener(socket.get(), bind_address, port)) {
#ifdef _WIN32
        u_long nonblocking = 1;
        if (::ioctlsocket(socket.get(), FIONBIO, &nonblocking) != 0) {
            throw std::system_error(socket_error(), std::system_category(), "ioctlsocket");
        }
#endif
    }

    SocketRuntime runtime;
    Socket socket;
    std::uint16_t port;
};

UdpListener::UdpListener(std::uint16_t port, std::string_view bind_address)
    : impl_(std::make_unique<Impl>(port, bind_address)) {}

UdpListener::~UdpListener() = default;

std::uint16_t UdpListener::local_port() const noexcept { return impl_->port; }

bool UdpListener::receive(Datagram& datagram) const {
    const auto socket = impl_->socket.get();
    if (!wait_for_datagram(socket)) {
        return false;
    }

    sockaddr_in source{};
    auto source_size = static_cast<AddressLength>(sizeof(source));
    auto* source_address = reinterpret_cast<sockaddr*>(&source);
#ifdef _WIN32
    const auto length = static_cast<int>(datagram.buffer.size());
    const auto received = ::recvfrom(socket, datagram.buffer.data(), length, 0,
                                     source_address, &source_size);
#else
    const auto received = ::recvfrom(socket, datagram.buffer.data(), datagram.buffer.size(),
                                     MSG_DONTWAIT, source_address, &source_size);
#endif
    if (received < 0) {
        const int error = socket_error();
#ifdef _WIN32
        if (error == WSAEMSGSIZE) {
            datagram.size = datagram.buffer.size();
            return true;
        }
        if (error == WSAEWOULDBLOCK) {
            return false;
        }
#else
        if (error == EAGAIN || error == EWOULDBLOCK) {
            return false;
        }
#endif
        if (interrupted(error)) {
            return false;
        }
        throw std::system_error(error, std::system_category(), "recvfrom");
    }

    datagram.size = static_cast<std::size_t>(received);
    datagram.source = {source.sin_addr.s_addr, source.sin_port};
    return true;
}

}  // namespace detail
}  // namespace telemetry
