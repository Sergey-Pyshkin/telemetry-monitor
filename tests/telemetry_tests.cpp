#include "telemetry/protocol.hpp"
#include "telemetry/receiver.hpp"
#include "telemetry/udp.hpp"

#include <chrono>
#include <cstdint>
#include <exception>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

namespace {

using namespace std::chrono_literals;

void require(bool condition, std::string_view message)
{
    if (!condition) {
        throw std::runtime_error{std::string{message}};
    }
}

void check_protocol()
{
    constexpr auto last_sequence = std::numeric_limits<std::uint32_t>::max();
    constexpr auto last_uptime = std::numeric_limits<std::uint64_t>::max();
    const auto sample = telemetry::decode_sample("TLM1,4294967295,18446744073709551615,-12.75,3.125e0");
    require(sample.has_value(), "Parser rejected a valid telemetry record");
    require(sample->sequence == last_sequence, "Parser changed the sequence number");
    require(sample->uptime_ms == last_uptime, "Parser changed the device uptime");
    require(sample->temperature_c == -12.75, "Parser changed the temperature");
    require(sample->voltage_v == 3.125, "Parser changed the voltage");

    const telemetry::Sample original{42, 5'000, 0.12345678901234567, 3.3000000000000003};
    const auto round_trip = telemetry::decode_sample(telemetry::encode_sample(original));
    require(round_trip.has_value(), "Decoder rejected the encoder output");
    require(round_trip->sequence == original.sequence && round_trip->uptime_ms == original.uptime_ms &&
                round_trip->temperature_c == original.temperature_c && round_trip->voltage_v == original.voltage_v,
            "Round-trip conversion lost sample information");

    static constexpr char with_null[] = "TLM1,10,1000,12.75,3.125\0trailing";
    constexpr std::string_view malformed[] = {
        "",
        "TLM2,10,1000,12.75,3.125",
        "TLM1,10,1000,12.75",
        "TLM1,10,1000,12.75,3.125,extra",
        "TLM1,,1000,12.75,3.125",
        "TLM1,-1,1000,12.75,3.125",
        "TLM1,+1,1000,12.75,3.125",
        "TLM1,4294967296,1000,12.75,3.125",
        "TLM1,10,18446744073709551616,12.75,3.125",
        "TLM1,10,1000, 12.75,3.125",
        "TLM1,10,1000,12.75C,3.125",
        "TLM1,10,1000,nan,3.125",
        "TLM1,10,1000,12.75,inf",
        "TLM1,10,1000,12.75,1e9999",
        "TLM1,10,1000,12.75,3.125\n",
        {with_null, sizeof(with_null) - 1},
    };
    for (const auto packet : malformed) {
        if (telemetry::decode_sample(packet)) {
            throw std::runtime_error{"Parser accepted malformed input: " + std::string{packet}};
        }
    }
}

telemetry::Snapshot wait_for_counts(const telemetry::Receiver& receiver, std::uint64_t accepted,
                                    std::uint64_t rejected)
{
    const auto deadline = std::chrono::steady_clock::now() + 3s;
    do {
        const auto snapshot = receiver.snapshot();
        require(snapshot.error.empty(), snapshot.error);
        if (snapshot.accepted >= accepted && snapshot.rejected >= rejected) {
            require(snapshot.accepted == accepted && snapshot.rejected == rejected,
                    "Receiver counted an unexpected number of datagrams");
            return snapshot;
        }
        std::this_thread::sleep_for(5ms);
    } while (std::chrono::steady_clock::now() < deadline);

    throw std::runtime_error{"Timed out waiting for UDP counters (accepted " + std::to_string(accepted) +
                             ", rejected " + std::to_string(rejected) + ")"};
}

void check_loopback()
{
    telemetry::Receiver receiver{0, "127.0.0.1"};
    const auto port = receiver.local_port();
    require(port != 0, "Receiver did not report its assigned port");
    telemetry::UdpSender sender{"127.0.0.1", port};

    // Wait after each datagram so the checks do not depend on UDP delivery order.
    sender.send("TLM1,4294967295,1000,22.5,3.125");
    const auto first = wait_for_counts(receiver, 1, 0);
    require(first.latest.has_value() && first.latest->temperature_c == 22.5 && first.dropped == 0,
            "Receiver did not store the first sample");

    sender.send("invalid");
    const auto after_invalid = wait_for_counts(receiver, 1, 1);
    require(after_invalid.latest.has_value() && after_invalid.latest->sequence == first.latest->sequence,
            "A malformed datagram replaced the latest sample");

    // The packet is numerically valid even if the trailing zeros are truncated.
    sender.send("TLM1,0,1500,23.25,3.125" + std::string(300, '0'));
    wait_for_counts(receiver, 1, 2);

    sender.send(telemetry::encode_sample({1, 2'000, 23.25, 3.25}));
    const auto after_wrap = wait_for_counts(receiver, 2, 2);
    require(after_wrap.latest.has_value() && after_wrap.latest->sequence == 1 && after_wrap.dropped == 1,
            "Receiver did not count exactly one missing packet across sequence wraparound");

    sender.send("TLM1,4294967295,1000,22.5,3.125");
    const auto after_late = wait_for_counts(receiver, 3, 2);
    require(after_late.dropped == 1, "A late datagram introduced an additional sequence gap");

    sender.send("TLM1,2,2500,23.5,3.125");
    const auto after_next = wait_for_counts(receiver, 4, 2);
    require(after_next.latest.has_value() && after_next.latest->sequence == 2 && after_next.dropped == 1,
            "A late datagram moved the sequence baseline backward");
}

}  // namespace

int main()
{
    try {
        check_protocol();
        check_loopback();
        std::cout << "Telemetry protocol and UDP loopback checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
