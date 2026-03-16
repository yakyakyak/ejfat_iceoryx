# iceoryx + E2SAR Integration Design

## Context

This plan designs a C++ library enabling bidirectional data flow between iceoryx (zero-copy local IPC) and E2SAR (EJFAT network transport). The project directory `/Users/yak/Projects/Claude/ejfat_iceoryx` is currently empty (greenfield).

**Target Data Flow Patterns:**
1. **Full Pipeline**: `iceoryx -> E2SAR Segmenter -> EJFAT LB -> E2SAR Reassembler -> iceoryx`
2. **User Processing Loop**: `E2SAR Receiver -> iceoryx (user processing) -> E2SAR Sender`

---

## Architecture Overview

```
┌─────────────────────────────────────────────────────────────────────────┐
│                        Pattern 1: Full Pipeline                         │
├─────────────────────────────────────────────────────────────────────────┤
│                                                                         │
│  [Local Publisher] ──► [iceoryx SHM] ──► [IceoryxToE2sarGateway]       │
│                                                 │                       │
│                                                 ▼                       │
│                                          [E2SAR Segmenter]              │
│                                                 │                       │
│                                          [EJFAT LB / UDP]               │
│                                                 │                       │
│                                                 ▼                       │
│                                         [E2SAR Reassembler]             │
│                                                 │                       │
│  [Local Subscriber] ◄── [iceoryx SHM] ◄── [E2sarToIceoryxGateway]      │
│                                                                         │
└─────────────────────────────────────────────────────────────────────────┘

┌─────────────────────────────────────────────────────────────────────────┐
│                     Pattern 2: User Processing Loop                     │
├─────────────────────────────────────────────────────────────────────────┤
│                                                                         │
│  [E2SAR Reassembler] ──► [E2sarToIceoryxGateway] ──► [iceoryx SHM]     │
│                                                            │            │
│                                                            ▼            │
│                                                    [User Process]       │
│                                                            │            │
│  [E2SAR Segmenter] ◄── [IceoryxToE2sarGateway] ◄── [iceoryx SHM]       │
│                                                                         │
└─────────────────────────────────────────────────────────────────────────┘
```

---

## Project Structure

```
ejfat_iceoryx/
├── include/ejfat_iceoryx/
│   ├── gateway/
│   │   ├── IceoryxToE2sarGateway.hpp    # iceoryx -> E2SAR
│   │   ├── E2sarToIceoryxGateway.hpp    # E2SAR -> iceoryx
│   │   └── BidirectionalGateway.hpp     # Combined (Pattern 2)
│   ├── config/
│   │   ├── GatewayConfig.hpp            # YAML config parser
│   │   └── ServiceDescription.hpp       # iceoryx service wrapper
│   ├── metrics/
│   │   └── GatewayMetrics.hpp           # Unified metrics
│   └── ejfat_iceoryx.hpp                # Main include
├── src/
│   ├── gateway/
│   ├── config/
│   └── metrics/
├── apps/
│   ├── iox_to_e2sar_gw.cpp              # Standalone gateway
│   ├── e2sar_to_iox_gw.cpp
│   └── bidirectional_gw.cpp
├── test/
│   ├── unit/
│   └── integration/
│       └── test_loopback.cpp            # Back-to-back without HW
├── config/
│   ├── gateway_direct.yaml              # Loopback testing config
│   └── gateway_production.yaml
├── CMakeLists.txt
└── README.md
```

---

## Core Components

### 1. IceoryxToE2sarGateway
Subscribes to iceoryx topics, forwards to E2SAR Segmenter.

```cpp
class IceoryxToE2sarGateway {
public:
    struct Config {
        std::string ejfatUri;
        uint16_t dataId;
        uint32_t eventSrcId;
        e2sar::Segmenter::SegmenterFlags segmenterFlags;
        std::string runtimeName;
        std::vector<ServiceDescription> subscriptions;
    };

    result<void> start();
    void stop();
    GatewayMetrics getMetrics() const;
};
```

### 2. E2sarToIceoryxGateway
Receives from E2SAR Reassembler, publishes to iceoryx.

```cpp
class E2sarToIceoryxGateway {
public:
    struct Config {
        std::string ejfatUri;
        boost::asio::ip::address dataIp;
        uint16_t startingPort;
        size_t numRecvThreads;
        e2sar::Reassembler::ReassemblerFlags reassemblerFlags;
        std::string runtimeName;
        ServiceDescription publication;
    };

    result<void> registerWorker(const std::string& nodeName);
    result<void> start();
    void stop();
    GatewayMetrics getMetrics() const;
};
```

### 3. BidirectionalGateway
Combines both gateways for Pattern 2 (user processing loop).

```cpp
class BidirectionalGateway {
public:
    struct Config {
        E2sarToIceoryxGateway::Config inboundConfig;
        IceoryxToE2sarGateway::Config outboundConfig;
    };

    result<void> start();
    void stop();
    GatewayMetrics getInboundMetrics() const;
    GatewayMetrics getOutboundMetrics() const;
};
```

---

## Threading Model

```
IceoryxToE2sarGateway:
├── Gateway Worker Thread
│   ├── WaitSet (event-driven iceoryx reception)
│   └── Forwarder (calls Segmenter::addToSendQueue)
└── [E2SAR Threads: Send + Sync]

E2sarToIceoryxGateway:
├── Gateway Worker Thread
│   └── Receiver Loop (Reassembler::recvEvent -> iceoryx publish)
└── [E2SAR Threads: N Recv + GC + SendState]
```

**Key Design Decisions:**
- WaitSet for efficient event-driven iceoryx reception
- UntypedPublisher/UntypedSubscriber for raw byte gateway operations
- Internal lock-free queue to decouple iceoryx from E2SAR
- Non-blocking E2SAR sends with callbacks

---

## YAML Configuration Schema

```yaml
gateway:
  name: "ejfat_iceoryx_gateway"
  log_level: "INFO"

e2sar:
  uri: "ejfat://token@cp-host:18347/lb/1?sync=sync:12345&data=lb:19522"
  segmenter:
    data_id: 0
    event_src_id: 1
    use_cp: true
    mtu: 9000
    sync_period_ms: 1000
    num_send_sockets: 4
    snd_socket_buf_size: 8388608
    rate_gbps: -1.0
  reassembler:
    starting_port: 19522
    num_recv_threads: 2
    use_cp: true
    with_lb_header: false    # true for back-to-back testing
    event_timeout_ms: 500
    rcv_socket_buf_size: 8388608

iceoryx:
  runtime_name: "ejfat_gateway"
  subscriptions:
    - service: "DAQ"
      instance: "Camera1"
      event: "Frame"
  publication:
    service: "EJFAT"
    instance: "Receiver"
    event: "Event"

mode:
  type: "bidirectional"   # iox_to_e2sar | e2sar_to_iox | bidirectional

worker:
  name: "worker-01"
  weight: 1.0
```

---

## Test Strategy

**Back-to-back testing** (no EJFAT hardware required):
- Set `useCP: false` on both Segmenter and Reassembler
- Set `withLBHeader: true` on Reassembler
- Use localhost addresses

```yaml
# config/gateway_direct.yaml - loopback testing
e2sar:
  uri: "ejfat://x@127.0.0.1:9999/lb/1?sync=127.0.0.1:12345&data=127.0.0.1:10000"
  segmenter:
    use_cp: false
  reassembler:
    starting_port: 10000
    use_cp: false
    with_lb_header: true
```

**Test Cases:**
1. Unit tests - Config parsing, metrics, ServiceDescription
2. Loopback test - Full pipeline on localhost
3. Multi-topic test - Multiple iceoryx services
4. Bidirectional test - Pattern 2 user processing loop

---

## Dependencies

| Dependency | Purpose |
|------------|---------|
| iceoryx_posh | Publisher/Subscriber API |
| iceoryx_hoofs | Utilities and containers |
| E2SAR | Segmenter/Reassembler |
| yaml-cpp | Configuration parsing |
| Boost (thread, asio, log) | Threading, networking, logging |
| GTest | Unit testing |

---

## Implementation Phases

### Phase 1: Project Setup
- [ ] CMakeLists.txt with dependencies
- [ ] ServiceDescription wrapper
- [ ] GatewayConfig YAML parser
- [ ] GatewayMetrics implementation

### Phase 2: IceoryxToE2sarGateway
- [ ] Single-subscription implementation
- [ ] Multi-subscription with WaitSet
- [ ] Async send with callbacks

### Phase 3: E2sarToIceoryxGateway
- [ ] Basic receive and publish loop
- [ ] UntypedPublisher integration
- [ ] Worker registration (for CP mode)

### Phase 4: Testing
- [ ] Loopback integration test
- [ ] Multi-topic test
- [ ] Unit tests for config/metrics

### Phase 5: BidirectionalGateway + Apps
- [ ] Combined gateway for Pattern 2
- [ ] Standalone gateway executables
- [ ] Documentation and examples

---

## Verification

1. **Build**: `mkdir build && cd build && cmake .. && make`
2. **Unit tests**: `ctest --output-on-failure`
3. **Loopback test** (requires RouDi running):
   - Terminal 1: `iox-roudi`
   - Terminal 2: `./test_loopback`
4. **Manual pipeline test**:
   - Start RouDi
   - Start `e2sar_to_iox_gw` with direct config
   - Start `iox_to_e2sar_gw` with direct config
   - Run test publisher/subscriber

---

## Reference Files

- `~/.claude/skills/e2sar-integration/skill.md` - E2SAR API patterns
- `~/Projects/Claude/ejfat_reliable/E2SAR/include/e2sarDPSegmenter.hpp` - Segmenter API
- `~/Projects/Claude/ejfat_reliable/E2SAR/include/e2sarDPReassembler.hpp` - Reassembler API
- `~/Projects/Claude/ejfat_reliable/E2SAR/test/e2sar_reas_test.cpp` - Back-to-back test pattern

---

## Example Usage

### Standalone Gateway Process
```cpp
#include <ejfat_iceoryx/ejfat_iceoryx.hpp>

int main(int argc, char* argv[]) {
    auto config = ejfat_iceoryx::GatewayConfig::loadFromFile(argv[1]);
    ejfat_iceoryx::IceoryxToE2sarGateway gateway(config->toIoxToE2sarConfig());

    gateway.start();

    while (running) {
        auto metrics = gateway.getMetrics();
        std::cout << "Forwarded: " << metrics.messagesForwarded << "\n";
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }

    gateway.stop();
}
```

### Embedded in User Application
```cpp
#include <ejfat_iceoryx/ejfat_iceoryx.hpp>

class MyProcessor {
    std::unique_ptr<E2sarToIceoryxGateway> inbound_;
    std::unique_ptr<IceoryxToE2sarGateway> outbound_;
    iox::popo::UntypedSubscriber subscriber_;
    iox::popo::UntypedPublisher publisher_;

public:
    void run() {
        inbound_->start();
        outbound_->start();

        while (running_) {
            subscriber_.take().and_then([this](auto& payload) {
                auto result = processData(payload);
                publisher_.loan(result.size()).and_then([&](auto& sample) {
                    std::memcpy(sample.get(), result.data(), result.size());
                    sample.publish();
                });
            });
        }
    }
};
```
