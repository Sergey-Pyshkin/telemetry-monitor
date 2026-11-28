#include "telemetry/protocol.hpp"
#include "telemetry/udp.hpp"

#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <exception>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>

namespace {

struct Options {
    std::string host = "127.0.0.1";
    std::uint16_t port = 45454;
    std::chrono::milliseconds interval{250};
    std::uint64_t count = 0;
};

void print_usage(std::ostream& output)
{
    output << "Usage: telemetry_simulator [host [port [interval-ms [count]]]]\n"
           << "Defaults: 127.0.0.1 45454 250 0\n"
           << "A count of 0 sends continuously. Press Ctrl+C to stop.\n";
}

std::uint64_t parse_number(
    std::string_view text, std::uint64_t minimum, std::uint64_t maximum,
    std::string_view name)
{
    if (text.empty()) {
        throw std::invalid_argument(std::string(name) + " must be a decimal integer");
    }
    std::uint64_t value = 0;
    const auto* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end ||
        value < minimum || value > maximum) {
        throw std::invalid_argument(
            std::string(name) + " must be between " + std::to_string(minimum) +
            " and " + std::to_string(maximum));
    }
    return value;
}

Options parse_options(int argc, char* argv[])
{
    if (argc > 5) {
        throw std::invalid_argument("too many arguments");
    }
    Options options;
    if (argc >= 2) {
        options.host = argv[1];
        if (options.host.empty() || options.host.front() == '-') {
            throw std::invalid_argument("host must be an IPv4 address or hostname");
        }
    }
    if (argc >= 3) {
        options.port = static_cast<std::uint16_t>(parse_number(argv[2], 1, 65535, "port"));
    }
    if (argc >= 4) {
        options.interval = std::chrono::milliseconds(parse_number(argv[3], 1, 60000, "interval"));
    }
    if (argc >= 5) {
        options.count = parse_number(
            argv[4], 0, std::numeric_limits<std::uint64_t>::max(), "count");
    }
    return options;
}

void run(const Options& options)
{
    using Clock = std::chrono::steady_clock;
    telemetry::UdpSender sender(options.host, options.port);
    std::cout << "Sending telemetry to " << options.host << ':' << options.port
              << " every " << options.interval.count() << " ms\n" << std::flush;

    const auto started = Clock::now();
    std::uint32_t sequence = 0;
    std::uint64_t remaining = options.count;
    for (;;) {
        const auto elapsed = Clock::now() - started;
        const double seconds = std::chrono::duration<double>(elapsed).count();
        const telemetry::Sample sample{
            sequence++,
            static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count()),
            42.0 + 4.0 * std::sin(seconds / 3.0),
            3.3 + 0.08 * std::sin(seconds / 2.0),
        };
        sender.send(telemetry::encode_sample(sample));
        if (options.count != 0 && --remaining == 0) {
            break;
        }
        std::this_thread::sleep_for(options.interval);
    }
}

}  // namespace

int main(int argc, char* argv[])
{
    if (argc == 2 && (std::string_view(argv[1]) == "--help" ||
                      std::string_view(argv[1]) == "-h")) {
        print_usage(std::cout);
        return 0;
    }

    Options options;
    try {
        options = parse_options(argc, argv);
    } catch (const std::invalid_argument& error) {
        std::cerr << "Argument error: " << error.what() << '\n';
        print_usage(std::cerr);
        return 2;
    }

    try {
        run(options);
    } catch (const std::exception& error) {
        std::cerr << "Simulator error: " << error.what() << '\n';
        return 1;
    }
}
