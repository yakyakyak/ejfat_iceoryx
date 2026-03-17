# ejfat_iceoryx: iceoryx ↔ E2SAR Integration Library

Bidirectional gateway library enabling integration between Eclipse iceoryx (zero-copy local IPC) and E2SAR (EJFAT network transport).

## Features

- **IceoryxToE2sarGateway**: Forward local iceoryx data to EJFAT network
- **E2sarToIceoryxGateway**: Receive EJFAT data and publish to local iceoryx
- **BidirectionalGateway**: Combined gateway for user processing loops
- **Multi-Path Support**: Fan-out data to multiple independent E2SAR paths
- **YAML Configuration**: External configuration without code changes
- **Back-to-back Testing**: Localhost testing without EJFAT hardware
- **Comprehensive E2E Tests**: Single-path and multi-path integrity validation
- **Zero-copy Local**: iceoryx shared memory for ultra-low latency
- **High-performance Network**: E2SAR/EJFAT for WAN transport

## Architecture

```
┌─────────────────────────────────────────────────────────────────┐
│                   IceoryxToE2sarGateway                         │
│  [iceoryx Publisher] → [Gateway] → [E2SAR Segmenter] → EJFAT    │
└─────────────────────────────────────────────────────────────────┘

┌─────────────────────────────────────────────────────────────────┐
│                   E2sarToIceoryxGateway                         │
│  EJFAT → [E2SAR Reassembler] → [Gateway] → [iceoryx Subscriber]│
└─────────────────────────────────────────────────────────────────┘
```

## Dependencies

### Required
- **iceoryx** 2.95.0+ (via Conan)
- **E2SAR** (from ~/Projects/E2SAR)
- **Boost** 1.85+ (thread, log, filesystem, program_options, chrono, url)
- **gRPC++** and **Protobuf**
- **yaml-cpp**
- **GoogleTest** (for testing)
- **CMake** 3.16+
- **C++17** compatible compiler

### Setup Conda Environment

```bash
conda create -n e2sar-dev \
    boost=1.85 \
    grpcio \
    protobuf \
    yaml-cpp \
    gtest \
    cmake

conda activate e2sar-dev
```

### Install iceoryx via Conan

```bash
cd ejfat_iceoryx
conan install . --output-folder=build/build/Release --build=missing \
    -s build_type=Release -c tools.system.package_manager:mode=install
```

## Building

```bash
# Configure with Conan toolchain
cd build/build/Release
cmake ../../.. \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE=generators/conan_toolchain.cmake

# Build all components
cmake --build .

# Build specific targets
cmake --build . --target ejfat_iceoryx
cmake --build . --target test_e2e_integrity
cmake --build . --target test_e2e_multipath_integrity
```

### Build Options

- `BUILD_SIMPLE_TEST=ON` - Build simple E2SAR test without iceoryx (default: ON)
- `BUILD_WITH_ICEORYX=ON` - Build iceoryx integration components (default: ON)

## Quick Start

### 1. Start RouDi (iceoryx daemon)

```bash
iox-roudi
```

### 2. Run Loopback Test

Test the full pipeline on localhost without EJFAT hardware:

```bash
# Terminal 1: Start receiver gateway
./build/e2sar_to_iox_gw config/loopback_receiver.yaml

# Terminal 2: Start sender gateway
./build/iox_to_e2sar_gw config/loopback_sender.yaml

# Terminal 3: Run integration test
./build/test_loopback
```

## Usage

### Standalone Gateway Applications

**iceoryx → E2SAR:**
```bash
./iox_to_e2sar_gw config/my_sender.yaml
```

**E2SAR → iceoryx:**
```bash
./e2sar_to_iox_gw config/my_receiver.yaml
```

**Bidirectional:**
```bash
./bidirectional_gw config/my_bidirectional.yaml
```

### Embedded in Your Application

```cpp
#include <ejfat_iceoryx/ejfat_iceoryx.hpp>

// Configure gateway
ejfat_iceoryx::E2sarToIceoryxGateway::Config config;
config.ejfatUri = "ejfat://token@lb.example.com:18347/lb/1?...";
config.dataIp = "192.168.1.10";
config.startingPort = 19522;
config.publication = {"EJFAT", "Receiver", "Event"};

// Create and start
ejfat_iceoryx::E2sarToIceoryxGateway gateway(config);
gateway.registerWorker("my-worker");
gateway.start();

// Your application logic here

gateway.stop();
```

## Configuration

### Example YAML Configuration

```yaml
gateway:
  name: "my_gateway"
  log_level: "INFO"

e2sar:
  uri: "ejfat://user@lb-host:18347/lb/1?sync=sync-addr:12345&data=data-addr:19522"

  segmenter:
    data_id: 100
    event_src_id: 1000
    use_cp: true
    mtu: 9000

  reassembler:
    data_ip: "192.168.1.10"
    starting_port: 19522
    num_recv_threads: 4
    use_cp: true
    with_lb_header: false  # true for back-to-back testing

iceoryx:
  runtime_name: "my_gateway"

  subscriptions:
    - service: "DAQ"
      instance: "Camera1"
      event: "Frame"

  publication:
    service: "EJFAT"
    instance: "Receiver"
    event: "Event"

mode:
  type: "iox_to_e2sar"  # or e2sar_to_iox, bidirectional

worker:
  name: "worker-01"
  weight: 1.0
```

### Back-to-Back Testing Configuration

For localhost testing without EJFAT hardware:

**Sender:**
```yaml
e2sar:
  uri: "ejfat://test@127.0.0.1:9999/lb/1?sync=127.0.0.1:12345&data=127.0.0.1:10000"
  segmenter:
    use_cp: false  # No control plane
```

**Receiver:**
```yaml
e2sar:
  uri: "ejfat://test@127.0.0.1:9999/lb/1?sync=127.0.0.1:12345&data=127.0.0.1"
  reassembler:
    starting_port: 10000
    use_cp: false
    with_lb_header: true  # CRITICAL for back-to-back
```

## Documentation

- [E2E Test README](test/integration/e2e/README.md) - End-to-end integrity test suite
- [Multi-Path Implementation](test/integration/e2e/MULTIPATH_IMPLEMENTATION.md) - Multi-path parallel testing details

## Project Structure

```
ejfat_iceoryx/
├── include/ejfat_iceoryx/           # Public headers
│   ├── gateway/                     # Gateway implementations
│   ├── config/                      # Configuration utilities
│   └── metrics/                     # Performance metrics
├── src/                             # Implementation files
│   ├── gateway/
│   ├── config/
│   └── metrics/
├── test/
│   ├── integration/
│   │   ├── e2e/                    # End-to-end integrity tests
│   │   │   ├── e2e_common.{hpp,cpp}
│   │   │   ├── e2e_sender.cpp
│   │   │   ├── e2e_receiver.cpp
│   │   │   ├── test_e2e_integrity.cpp
│   │   │   └── test_e2e_multipath_integrity.cpp
│   │   └── test_loopback.cpp
│   ├── performance/                # Throughput benchmarks
│   │   ├── baseline_sender.cpp
│   │   ├── baseline_receiver.cpp
│   │   └── test_throughput.cpp
│   └── simple_e2sar_test.cpp      # Basic E2SAR test
├── conanfile.txt                   # Conan dependencies
└── CMakeLists.txt                  # Build configuration
```

## Testing

### Prerequisites

Start the iceoryx daemon (RouDi):
```bash
~/.conan2/p/b/iceor*/b/build/Release/iox-roudi
```

### Integration Tests

**Loopback Test:**
```bash
./build/build/Release/test_loopback
```

### End-to-End Integrity Tests

**Single-Path Tests:**
```bash
./build/build/Release/test_e2e_integrity
```

Tests include:
- Single message tests (256B, 4KB, 64KB)
- Burst tests (100 messages)
- Ordering verification
- Checksum validation
- Stress patterns (bit-flip detection)

**Multi-Path Parallel Tests:**

Tests iceoryx zero-copy fan-out with multiple independent E2SAR paths:

```bash
./build/build/Release/test_e2e_multipath_integrity

# Run specific test
./build/build/Release/test_e2e_multipath_integrity --gtest_filter=E2EMultiPathTest.MultiPath_Burst
```

Tests include:
- `MultiPath_Basic`: 256B × 10 messages
- `MultiPath_Burst`: 256B × 100 messages
- `MultiPath_LargeMsg`: 64KB × 10 messages
- `MultiPath_Checksum`: 2KB × 50 messages
- `MultiPath_Stress`: 1KB × 100 messages

Each test validates:
- Data integrity on both independent paths
- iceoryx zero-copy fan-out
- E2SAR segmentation/reassembly
- Gateway forwarding metrics

### Performance Tests

```bash
# Start baseline receiver
./build/build/Release/baseline_receiver &

# Run throughput test
./build/build/Release/test_throughput
```

## Performance

- **Local IPC**: Zero-copy via iceoryx shared memory
- **Network**: E2SAR provides UDP-based segmentation and reassembly
- **Throughput**: Limited only by network bandwidth and E2SAR configuration
- **Latency**: Minimal overhead from gateway forwarding

## License

This project is licensed under the BSD 3-Clause License with additional provisions from Lawrence Berkeley National Laboratory. See the [LICENSE](LICENSE) file for details.

Copyright (c) 2025, The Regents of the University of California, through Lawrence Berkeley National Laboratory.

## Acknowledgments

This project integrates:
- [Eclipse iceoryx](https://iceoryx.io/) - Zero-copy shared memory IPC framework
- [EJFAT E2SAR](https://github.com/JeffersonLab/E2SAR) - High-speed network transport library
- Developed in collaboration with ESnet and Thomas Jefferson National Accelerator Facility

## Contributing

Contributions are welcome! Please ensure:
- Code follows C++17 standards
- All tests pass (`test_e2e_integrity`, `test_e2e_multipath_integrity`)
- New features include appropriate tests and documentation

## Support

For issues, questions, or feature requests:
- Open an issue on [GitHub](https://github.com/yakyakyak/ejfat_iceoryx/issues)
- See documentation in [test/integration/e2e/](test/integration/e2e/)
