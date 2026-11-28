# Telemetry Monitor

[Документация на русском](README.md)

Telemetry Monitor is a C++20 desktop application for Windows and Linux. It receives UDP/IPv4 datagrams and displays temperature, voltage, device uptime, packet counters and a temperature chart. A command-line simulator generates data for demonstrations without hardware.

## Build and test

Use CMake 3.21 or later, a C++20 compiler and Qt 6.2 or later with Widgets. Pass `-DTELEMETRY_BUILD_GUI=OFF` to build the core, simulator and tests without Qt.

On Windows, run the following from the project directory in PowerShell. Change the Qt path to your installed MSVC x64 kit. Visual Studio 2022 must include the Desktop development with C++ workload.

```powershell
$qt = 'C:\Qt\6.8.3\msvc2022_64'
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 "-DCMAKE_PREFIX_PATH=$qt"
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure

$env:Path = "$(Join-Path $qt bin);$env:Path"
Start-Process .\build\Release\telemetry_monitor.exe
.\build\Release\telemetry_simulator.exe
```

On Ubuntu Linux, install the dependencies and build from the terminal.

```bash
sudo apt install build-essential cmake qt6-base-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure

./build/telemetry_monitor &
./build/telemetry_simulator
```

In the Russian-language monitor, click **Запустить** (Start) with address `127.0.0.1` and UDP port `45454`. The simulator uses these settings by default. To send a finite burst, pass `127.0.0.1 45454 100 20` to send 20 samples at 100 ms intervals. When receiving from an external device, bind to the PC's LAN address or `0.0.0.0`, and point the device to the PC's LAN address and selected port. Use a trusted LAN.

## Design

One ASCII line of up to 256 bytes without a line ending fills each datagram. For example, `TLM1,17,4250,42.5,3.31` carries a 32-bit unsigned sequence number, a 64-bit unsigned uptime in milliseconds, temperature in degrees Celsius and voltage in volts. The monitor displays the last valid sample in arrival order. Sequence gaps provide an estimate of missing datagrams. A change in source address or port restarts sequence tracking. Late arrivals do not reduce the accumulated estimate.

The receiving socket is owned by a background `std::jthread`. Qt polls a mutex-protected snapshot from the main thread. The core owns its Winsock or POSIX sockets through RAII and can run without Qt. CTest verifies parsing and datagram exchange over the loopback interface. The [FreeRTOS/lwIP example](embedded/README.md) shows how board firmware can send compatible samples.
