# Build and Test Guide

## Prerequisites

### Required Dependencies

1. **iceoryx** (via package manager)
   ```bash
   # macOS
   brew install iceoryx

   # Ubuntu/Debian
   sudo apt-get install iceoryx-posh iceoryx-hoofs
   ```

2. **E2SAR** (system-installed with pkg-config)
   ```bash
   # Verify E2SAR is installed
   pkg-config --modversion e2sar
   pkg-config --cflags e2sar
   pkg-config --libs e2sar
   ```

3. **yaml-cpp**
   ```bash
   # macOS
   brew install yaml-cpp

   # Ubuntu/Debian
   sudo apt-get install libyaml-cpp-dev
   ```

4. **Boost**
   ```bash
   # macOS
   brew install boost

   # Ubuntu/Debian
   sudo apt-get install libboost-all-dev
   ```

5. **GTest** (for testing)
   ```bash
   # macOS
   brew install googletest

   # Ubuntu/Debian
   sudo apt-get install libgtest-dev
   ```

## Building

### Step 1: Configure

```bash
cd /Users/yak/Projects/Claude/ejfat_iceoryx
mkdir build
cd build
cmake ..
```

Expected output:
```
-- Found iceoryx_posh
-- Found iceoryx_hoofs
-- Found yaml-cpp
-- Found E2SAR via pkg-config
-- Configuring done
-- Generating done
```

### Step 2: Build

```bash
make -j$(nproc)
```

This will build:
- `libejfat_iceoryx.a` - Main library
- `iox_to_e2sar_gw` - Standalone outbound gateway
- `e2sar_to_iox_gw` - Standalone inbound gateway
- `bidirectional_gw` - Bidirectional gateway
- `test_loopback` - Integration test

### Step 3: Install (Optional)

```bash
sudo make install
```

Installs to:
- Libraries: `/usr/local/lib`
- Headers: `/usr/local/include/ejfat_iceoryx`
- Binaries: `/usr/local/bin`
- Configs: `/usr/local/etc/ejfat_iceoryx`

## Testing

### Back-to-Back Loopback Test (No EJFAT Hardware)

This test validates the full pipeline on localhost without requiring EJFAT infrastructure.

#### Terminal 1: Start RouDi

```bash
iox-roudi
```

Leave this running.

#### Terminal 2: Run Integration Test

```bash
cd build
./test_loopback
```

Expected output:
```
[==========] Running 1 test from 1 test suite.
[----------] Global test environment set-up.
[----------] 1 test from LoopbackTest
[ RUN      ] LoopbackTest.BasicLoopback
Outbound gateway: Received=10 Forwarded=10 Dropped=0
Inbound gateway: Received=10 Forwarded=10 Dropped=0
Test received: 10 messages
[       OK ] LoopbackTest.BasicLoopback (2500 ms)
[----------] 1 test from LoopbackTest (2500 ms total)
```

### Manual Loopback Test

#### Terminal 1: RouDi
```bash
iox-roudi
```

#### Terminal 2: Receiver Gateway
```bash
cd build
./e2sar_to_iox_gw ../config/loopback_receiver.yaml
```

Expected output:
```
E2SAR -> iceoryx Gateway
Loading config from: ../config/loopback_receiver.yaml
Gateway started successfully
Listening on ports: 10000-10000
Publishing to: Test/Sink/Data
Press Ctrl+C to stop
```

#### Terminal 3: Sender Gateway
```bash
cd build
./iox_to_e2sar_gw ../config/loopback_sender.yaml
```

Expected output:
```
iceoryx -> E2SAR Gateway
Loading config from: ../config/loopback_sender.yaml
Gateway started successfully
Subscriptions:
  - Test/Source/Data
Forwarding to: ejfat://test@127.0.0.1:9999/lb/1?sync=127.0.0.1:12345&data=127.0.0.1:10000
Press Ctrl+C to stop
```

#### Terminal 4: Test Publisher
```cpp
// test_publisher.cpp
#include <iceoryx_posh/popo/untyped_publisher.hpp>
#include <iceoryx_posh/runtime/posh_runtime.hpp>
#include <thread>
#include <cstring>

int main() {
    iox::runtime::PoshRuntime::initRuntime("TestPublisher");
    iox::popo::UntypedPublisher pub({"Test", "Source", "Data"});
    pub.offer();

    int count = 0;
    while (true) {
        pub.loan(256).and_then([&](auto& sample) {
            uint8_t* data = static_cast<uint8_t*>(sample.get());
            memset(data, count, 256);
            sample.publish();
            std::cout << "Published message " << count << "\n";
            count++;
        });
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
}
```

#### Terminal 5: Test Subscriber
```cpp
// test_subscriber.cpp
#include <iceoryx_posh/popo/untyped_subscriber.hpp>
#include <iceoryx_posh/runtime/posh_runtime.hpp>
#include <thread>

int main() {
    iox::runtime::PoshRuntime::initRuntime("TestSubscriber");
    iox::popo::UntypedSubscriber sub({"Test", "Sink", "Data"});

    while (true) {
        sub.take().and_then([](auto& payload) {
            const uint8_t* data = static_cast<const uint8_t*>(payload.get());
            std::cout << "Received message with value: " << static_cast<int>(data[0]) << "\n";
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}
```

You should see messages flow from Terminal 4 → Sender Gateway → Receiver Gateway → Terminal 5.

## Troubleshooting

### Build Errors

**Error: `iceoryx_posh not found`**
```bash
# Check if iceoryx is installed
pkg-config --modversion iceoryx_posh
# If not found, install iceoryx
```

**Error: `e2sar not found`**
```bash
# Check E2SAR installation
pkg-config --modversion e2sar
pkg-config --cflags e2sar

# If not found, install E2SAR or set PKG_CONFIG_PATH
export PKG_CONFIG_PATH=/path/to/e2sar/lib/pkgconfig:$PKG_CONFIG_PATH
```

**Error: `yaml-cpp not found`**
```bash
# Install yaml-cpp
brew install yaml-cpp  # macOS
sudo apt-get install libyaml-cpp-dev  # Linux
```

### Runtime Errors

**Error: `RouDi not running`**
```bash
# Start RouDi in separate terminal
iox-roudi
```

**Error: `Failed to start E2SAR Segmenter`**
- Check EJFAT URI is valid
- For loopback, ensure `use_cp: false`
- Check network interfaces are up

**Error: `Address already in use`**
- Another process is using the UDP port
- Change `starting_port` in config
- Or kill the other process

**Error: `Back-to-back test failing`**
- **CRITICAL**: Ensure `with_lb_header: true` on receiver
- Ensure `use_cp: false` on both sender and receiver
- Check sender data port matches receiver starting port

### Test Failures

**Test times out / no data received**
1. Check RouDi is running
2. Verify both gateways started successfully
3. Check firewall isn't blocking localhost UDP
4. Increase timeout in test code

**Data corruption / mismatch**
1. Check MTU settings
2. Verify `with_lb_header: true` for back-to-back
3. Check for dropped packets in metrics

## Configuration Tips

### For Maximum Throughput

```yaml
e2sar:
  segmenter:
    mtu: 9000              # Jumbo frames
    num_send_sockets: 8    # Parallel sends
    rate_gbps: -1.0        # Unlimited

  reassembler:
    num_recv_threads: 8    # Parallel receives
    rcv_socket_buf_size: 33554432  # 32 MB
```

### For Low Latency

```yaml
e2sar:
  segmenter:
    mtu: 1500              # Standard MTU
    num_send_sockets: 1    # Single socket

  reassembler:
    num_recv_threads: 1
    event_timeout_ms: 100  # Quick timeout
```

### For Testing

```yaml
gateway:
  log_level: "DEBUG"       # Verbose logging

e2sar:
  segmenter:
    use_cp: false          # No control plane
  reassembler:
    use_cp: false
    with_lb_header: true   # Back-to-back mode
```

## Next Steps

1. **Production Deployment**: See [GATEWAY_USAGE_GUIDE.md](GATEWAY_USAGE_GUIDE.md)
2. **Multi-Pipeline Setup**: See [MULTI_PIPELINE_EXAMPLE.md](MULTI_PIPELINE_EXAMPLE.md)
3. **Custom Integration**: See [DESIGN_PLAN.md](DESIGN_PLAN.md)

## Performance Benchmarking

```bash
# Build in Release mode for benchmarking
cmake -DCMAKE_BUILD_TYPE=Release ..
make

# Run with performance monitoring
./iox_to_e2sar_gw config.yaml &
watch -n 1 'grep "Rate=" /proc/$(pgrep iox_to_e2sar)/fd/1'
```

## Development

### Adding New Features

1. Update headers in `include/ejfat_iceoryx/`
2. Implement in `src/`
3. Add tests in `test/`
4. Update CMakeLists.txt if needed
5. Rebuild: `make -j$(nproc)`

### Debugging

```bash
# Build with debug symbols
cmake -DCMAKE_BUILD_TYPE=Debug ..
make

# Run with GDB
gdb ./test_loopback
(gdb) run
```

### Code Style

- C++17 standard
- RAII for all resources
- PIMPL pattern for gateway implementations
- Atomic operations for metrics
- No exceptions in hot paths
