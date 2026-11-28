#include "telemetry/receiver.hpp"

#include "telemetry/udp.hpp"

#include <exception>
#include <mutex>
#include <stop_token>
#include <thread>

namespace telemetry {

struct Receiver::Impl {
    Impl(std::uint16_t port, std::string_view bind_address)
        : listener(port, bind_address),
          worker([this](std::stop_token stop) { receive_loop(stop); }) {}

    void receive_loop(std::stop_token stop) {
        try {
            detail::Datagram datagram;
            while (!stop.stop_requested()) {
                if (!listener.receive(datagram)) {
                    continue;
                }

                const auto sample = decode_sample({datagram.buffer.data(), datagram.size});
                const std::lock_guard lock(mutex);
                if (!sample) {
                    ++state.rejected;
                    continue;
                }
                ++state.accepted;
                state.latest = sample;
                track_sequence(datagram.source, *sample);
            }
        } catch (const std::exception& error) {
            const std::lock_guard lock(mutex);
            state.error = error.what();
        }
    }

    void track_sequence(const detail::Endpoint& endpoint, const Sample& sample) {
        if (!source || *source != endpoint) {
            source = endpoint;
            sequence_baseline = sample;
            return;
        }

        // A sequence advances by less than half the uint32 range, including at wraparound.
        constexpr std::uint32_t half_sequence_space = 0x80000000u;
        const std::uint32_t distance = sample.sequence - sequence_baseline.sequence;
        if (distance > 0 && distance < half_sequence_space) {
            state.dropped += distance - 1;
            sequence_baseline = sample;
        } else if (distance >= half_sequence_space && sample.sequence == 0 &&
                   sample.uptime_ms < sequence_baseline.uptime_ms) {
            // A sequence and uptime reset on the same endpoint indicate a likely device restart.
            sequence_baseline = sample;
        }
    }

    detail::UdpListener listener;
    std::mutex mutex;
    Snapshot state;
    std::optional<detail::Endpoint> source;
    Sample sequence_baseline;
    // Destroy the worker first so it stops while its socket and state still exist.
    std::jthread worker;
};

Receiver::Receiver(std::uint16_t port, std::string_view bind_address)
    : impl_(std::make_unique<Impl>(port, bind_address)) {}

Receiver::~Receiver() = default;

std::uint16_t Receiver::local_port() const noexcept { return impl_->listener.local_port(); }

Snapshot Receiver::snapshot() const {
    const std::lock_guard lock(impl_->mutex);
    return impl_->state;
}

}  // namespace telemetry
