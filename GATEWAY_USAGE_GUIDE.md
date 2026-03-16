# Gateway Usage Guide: iceoryx ↔ E2SAR Integration

This guide explains how to use the `IceoryxToE2sarGateway` and `E2sarToIceoryxGateway` components in your applications.

---

## Table of Contents

1. [Overview](#overview)
2. [IceoryxToE2sarGateway (Local → Network)](#iceoryxtoe2sargateway-local--network)
3. [E2sarToIceoryxGateway (Network → Local)](#e2sartoiceoryxgateway-network--local)
4. [Complete Pipeline Examples](#complete-pipeline-examples)
5. [Configuration Reference](#configuration-reference)
6. [Best Practices](#best-practices)

---

## Overview

The ejfat_iceoryx library provides two gateway components:

```
┌─────────────────────────────────────────────────────────────────┐
│                     IceoryxToE2sarGateway                       │
│  [iceoryx Publisher] → [Gateway] → [E2SAR Segmenter] → EJFAT    │
└─────────────────────────────────────────────────────────────────┘

┌─────────────────────────────────────────────────────────────────┐
│                     E2sarToIceoryxGateway                       │
│  EJFAT → [E2SAR Reassembler] → [Gateway] → [iceoryx Subscriber]│
└─────────────────────────────────────────────────────────────────┘
```

**Key Benefits:**
- **Zero-copy local IPC** via iceoryx shared memory
- **High-performance network transport** via E2SAR/EJFAT
- **Multiple subscribers** can consume the same data locally
- **Configurable via YAML** - no code changes needed

---

# IceoryxToE2sarGateway (Local → Network)

This gateway subscribes to iceoryx topics and forwards data to the EJFAT network via E2SAR Segmenter.

## Use Case
You have local data producers (detectors, cameras, sensors) publishing to iceoryx, and you want to send this data to remote systems via EJFAT.

---

## Pattern 1: Standalone Gateway Process (Recommended)

Run the gateway as a separate process that forwards data from any iceoryx publisher.

### Implementation

```cpp
// iox_to_e2sar_gw.cpp - Standalone executable
#include <ejfat_iceoryx/gateway/IceoryxToE2sarGateway.hpp>
#include <ejfat_iceoryx/config/GatewayConfig.hpp>
#include <signal.h>

std::atomic<bool> g_running{true};

void signalHandler(int) {
    g_running = false;
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <config.yaml>\n";
        return 1;
    }

    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);

    // Load YAML configuration
    auto config = ejfat_iceoryx::GatewayConfig::loadFromFile(argv[1]);
    if (!config) {
        std::cerr << "Failed to load config: " << config.error().message << "\n";
        return 1;
    }

    // Create gateway with config
    ejfat_iceoryx::IceoryxToE2sarGateway gateway(config->toIoxToE2sarConfig());

    // Start the gateway (starts threads, opens sockets)
    auto result = gateway.start();
    if (!result) {
        std::cerr << "Failed to start gateway: " << result.error().message << "\n";
        return 1;
    }

    std::cout << "Gateway running. Forwarding data to EJFAT...\n";

    // Main loop - just monitor metrics
    while (g_running && gateway.isRunning()) {
        std::this_thread::sleep_for(std::chrono::seconds(5));

        // Get and display metrics
        auto metrics = gateway.getMetrics();
        auto e2sar_stats = gateway.getSegmenterStats();

        std::cout << "Status:\n"
                  << "  Messages forwarded: " << metrics.messagesForwarded << "\n"
                  << "  Rate: " << metrics.getMessagesPerSecond() << " msg/s\n"
                  << "  Throughput: " << (metrics.getBytesPerSecond() / 1e9) << " GB/s\n"
                  << "  E2SAR send errors: " << e2sar_stats.errCnt << "\n";
    }

    // Clean shutdown
    std::cout << "Shutting down gateway...\n";
    gateway.stop();

    return 0;
}
```

### Configuration

**YAML config** (`config/camera_to_ejfat.yaml`):
```yaml
gateway:
  name: "camera_gateway"
  log_level: "INFO"

e2sar:
  uri: "ejfat://slac@lb.slac.stanford.edu:18347/lb/1?sync=192.168.1.10:12345&data=192.168.1.20:19522"
  segmenter:
    data_id: 5              # Unique ID for this gateway
    event_src_id: 100       # Unique event source ID
    use_cp: true            # Use EJFAT control plane
    mtu: 9000               # Jumbo frames
    num_send_sockets: 4     # Parallel send sockets
    rate_gbps: 10.0         # Rate limit (10 Gbps)

iceoryx:
  runtime_name: "camera_gateway"

  # Subscribe to multiple camera topics
  subscriptions:
    - service: "DAQ"
      instance: "Camera1"
      event: "Frame"
    - service: "DAQ"
      instance: "Camera2"
      event: "Frame"
    - service: "DAQ"
      instance: "Camera3"
      event: "Frame"

mode:
  type: "iox_to_e2sar"
```

### Running

```bash
# Terminal 1: Start RouDi (iceoryx daemon)
iox-roudi

# Terminal 2: Start your data producers (cameras, sensors, etc.)
./my_camera_app

# Terminal 3: Start the gateway
./iox_to_e2sar_gw config/camera_to_ejfat.yaml
```

### How It Works

1. **Gateway subscribes** to all specified iceoryx topics (`DAQ/Camera1/Frame`, etc.)
2. **WaitSet** efficiently waits for data on any subscribed topic
3. **When data arrives**, gateway receives it (zero-copy from shared memory)
4. **Forwards to E2SAR** Segmenter using `addToSendQueue()` (async, non-blocking)
5. **E2SAR** fragments and sends data via UDP to EJFAT load balancer

---

## Pattern 2: Embedded Gateway (In Your Application)

Embed the gateway directly in your data-producing application.

### Implementation

```cpp
// my_detector_app.cpp
#include <ejfat_iceoryx/gateway/IceoryxToE2sarGateway.hpp>
#include <iceoryx_posh/popo/publisher.hpp>
#include <iceoryx_posh/runtime/posh_runtime.hpp>

class DetectorApplication {
public:
    DetectorApplication() {
        // Initialize iceoryx runtime ONCE for the entire process
        iox::runtime::PoshRuntime::initRuntime("DetectorApp");

        // Create publisher for detector data
        publisher_ = std::make_unique<iox::popo::UntypedPublisher>(
            iox::capro::ServiceDescription{"DAQ", "Detector1", "Event"}
        );

        // Configure gateway to forward this data
        ejfat_iceoryx::IceoryxToE2sarGateway::Config gwConfig;
        gwConfig.runtimeName = "DetectorApp";  // Same runtime!
        gwConfig.ejfatUri = "ejfat://token@lb.example.com:18347/lb/1?sync=...&data=...";
        gwConfig.dataId = 1;
        gwConfig.eventSrcId = 100;

        // Subscribe to our own published data
        gwConfig.subscriptions = {{"DAQ", "Detector1", "Event"}};

        // E2SAR settings
        gwConfig.segmenterFlags.useCP = true;
        gwConfig.segmenterFlags.mtu = 9000;

        gateway_ = std::make_unique<ejfat_iceoryx::IceoryxToE2sarGateway>(gwConfig);
    }

    void start() {
        // Start the gateway
        auto result = gateway_->start();
        if (!result) {
            throw std::runtime_error("Gateway start failed");
        }

        std::cout << "Gateway started, forwarding to EJFAT\n";

        // Start detector readout
        runDetectorLoop();
    }

    void stop() {
        running_ = false;
        gateway_->stop();
    }

private:
    void runDetectorLoop() {
        running_ = true;
        uint64_t eventNum = 0;

        while (running_) {
            // Acquire detector data (your custom logic)
            auto detectorData = acquireDetectorData();

            // Publish to iceoryx (zero-copy locally)
            publisher_->loan(detectorData.size())
                .and_then([&](auto& sample) {
                    std::memcpy(sample.get(), detectorData.data(), detectorData.size());
                    sample.publish();
                })
                .or_else([](auto& error) {
                    std::cerr << "Failed to loan memory\n";
                });

            // Gateway automatically picks up and forwards to EJFAT

            if (++eventNum % 1000 == 0) {
                auto metrics = gateway_->getMetrics();
                std::cout << "Events published: " << eventNum
                          << ", Gateway forwarded: " << metrics.messagesForwarded << "\n";
            }
        }
    }

    std::vector<uint8_t> acquireDetectorData() {
        // Your detector readout code here
        return std::vector<uint8_t>(1024 * 1024);  // Example: 1MB event
    }

    std::unique_ptr<iox::popo::UntypedPublisher> publisher_;
    std::unique_ptr<ejfat_iceoryx::IceoryxToE2sarGateway> gateway_;
    std::atomic<bool> running_{false};
};

int main() {
    DetectorApplication app;

    signal(SIGINT, [](int) { /* set stop flag */ });

    app.start();
    app.stop();

    return 0;
}
```

### When to Use Embedded Pattern

- Your application is the **sole data producer**
- You want **tight integration** between production and forwarding
- You need to **correlate metrics** between acquisition and sending
- You want a **single process** instead of separate gateway

---

## Pattern 3: Dynamic Subscription Management

Add or remove topics at runtime without restarting the gateway.

```cpp
ejfat_iceoryx::IceoryxToE2sarGateway gateway(config);
gateway.start();

// Runtime: add a new camera that just came online
auto result = gateway.addSubscription({"DAQ", "Camera4", "Frame"});
if (!result) {
    std::cerr << "Failed to add subscription\n";
}

// Runtime: remove a camera that went offline
gateway.removeSubscription({"DAQ", "Camera2", "Frame"});

// Gateway continues forwarding other topics without interruption
```

---

## Key Characteristics

| Aspect | Behavior |
|--------|----------|
| **Threading** | Runs in separate thread (non-blocking) |
| **Data Copy** | Zero-copy from iceoryx publisher to gateway |
| **Multiple Topics** | Single gateway can forward many topics |
| **E2SAR Segmenter** | One Segmenter instance shared across all topics |
| **Backpressure** | Internal queue (default 256 events) handles bursts |
| **Async Send** | Non-blocking `addToSendQueue()` with callbacks |

---

# E2sarToIceoryxGateway (Network → Local)

This gateway receives data from EJFAT via E2SAR Reassembler and publishes to iceoryx for local consumption.

## Use Case
You have remote data arriving via EJFAT, and you want to distribute it to multiple local applications via iceoryx.

---

## Pattern 1: Standalone Receiver Gateway (Recommended)

Run the gateway as a separate process that receives from EJFAT and publishes to iceoryx.

### Implementation

```cpp
// e2sar_to_iox_gw.cpp - Standalone executable
#include <ejfat_iceoryx/gateway/E2sarToIceoryxGateway.hpp>
#include <ejfat_iceoryx/config/GatewayConfig.hpp>
#include <signal.h>

std::atomic<bool> g_running{true};

void signalHandler(int) {
    g_running = false;
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <config.yaml>\n";
        return 1;
    }

    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);

    // Load YAML configuration
    auto config = ejfat_iceoryx::GatewayConfig::loadFromFile(argv[1]);
    if (!config) {
        std::cerr << "Failed to load config: " << config.error().message << "\n";
        return 1;
    }

    // Create gateway
    ejfat_iceoryx::E2sarToIceoryxGateway gateway(config->toE2sarToIoxConfig());

    // Register with EJFAT control plane
    auto regResult = gateway.registerWorker("analysis-node-01");
    if (!regResult) {
        std::cerr << "Worker registration failed: " << regResult.error().message << "\n";
        return 1;
    }

    // Start the gateway (opens UDP ports, starts receive threads)
    auto result = gateway.start();
    if (!result) {
        std::cerr << "Failed to start gateway: " << result.error().message << "\n";
        return 1;
    }

    std::cout << "Gateway running. Receiving from EJFAT and publishing to iceoryx...\n";

    // Main loop - monitor metrics
    while (g_running && gateway.isRunning()) {
        std::this_thread::sleep_for(std::chrono::seconds(5));

        auto metrics = gateway.getMetrics();
        auto e2sar_stats = gateway.getReassemblerStats();

        std::cout << "Status:\n"
                  << "  Events received: " << e2sar_stats.eventSuccess << "\n"
                  << "  Published to iceoryx: " << metrics.messagesForwarded << "\n"
                  << "  Rate: " << metrics.getMessagesPerSecond() << " msg/s\n"
                  << "  Reassembly losses: " << e2sar_stats.reassemblyLoss << "\n"
                  << "  Total packets: " << e2sar_stats.totalPackets << "\n";
    }

    std::cout << "Shutting down gateway...\n";
    gateway.stop();

    return 0;
}
```

### Configuration

**YAML config** (`config/ejfat_to_analysis.yaml`):
```yaml
gateway:
  name: "analysis_gateway"
  log_level: "INFO"

e2sar:
  uri: "ejfat://slac@lb.slac.stanford.edu:18347/lb/1?sync=192.168.1.10:12345&data=192.168.1.30"

  reassembler:
    data_ip: "192.168.1.30"      # This node's IP address
    starting_port: 19522         # UDP port range starts here
    num_recv_threads: 4          # Parallel receive threads
    use_cp: true                 # Use EJFAT control plane
    with_lb_header: false        # Real EJFAT LB strips headers
    event_timeout_ms: 500        # Event reassembly timeout
    rcv_socket_buf_size: 8388608 # 8 MB socket buffer

iceoryx:
  runtime_name: "analysis_gateway"

  # Publish received events to this iceoryx topic
  publication:
    service: "EJFAT"
    instance: "Receiver"
    event: "DetectorEvent"

mode:
  type: "e2sar_to_iox"

worker:
  name: "analysis-node-01"
  weight: 1.0                    # Processing power weight
```

### Running

```bash
# Terminal 1: Start RouDi (iceoryx daemon)
iox-roudi

# Terminal 2: Start the receiver gateway
./e2sar_to_iox_gw config/ejfat_to_analysis.yaml

# Terminal 3: Start your analysis application (subscribes to iceoryx)
./my_analysis_app
```

### How It Works

1. **Gateway registers** with EJFAT control plane (if `use_cp: true`)
2. **Opens UDP sockets** on port range (19522-19525 for 4 threads)
3. **E2SAR Reassembler** receives UDP packets, reassembles events
4. **Gateway receives** complete events via `recvEvent()`
5. **Publishes to iceoryx** using UntypedPublisher (zero-copy to subscribers)
6. **Multiple local apps** can subscribe and receive the same data

---

## Pattern 2: Analysis Application with Embedded Gateway

Embed the gateway in your analysis application.

### Implementation

```cpp
// my_analysis_app.cpp
#include <ejfat_iceoryx/gateway/E2sarToIceoryxGateway.hpp>
#include <iceoryx_posh/popo/subscriber.hpp>
#include <iceoryx_posh/runtime/posh_runtime.hpp>

class AnalysisApplication {
public:
    AnalysisApplication() {
        // Initialize iceoryx runtime
        iox::runtime::PoshRuntime::initRuntime("AnalysisApp");

        // Configure gateway to receive from EJFAT
        ejfat_iceoryx::E2sarToIceoryxGateway::Config gwConfig;
        gwConfig.runtimeName = "AnalysisApp";
        gwConfig.ejfatUri = "ejfat://token@lb.example.com:18347/lb/1?sync=...&data=...";
        gwConfig.dataIp = boost::asio::ip::make_address("192.168.1.30");
        gwConfig.startingPort = 19522;
        gwConfig.numRecvThreads = 4;

        // Gateway will publish to this iceoryx topic
        gwConfig.publication = {"Analysis", "Input", "RawEvent"};

        // E2SAR settings
        gwConfig.reassemblerFlags.useCP = true;
        gwConfig.reassemblerFlags.eventTimeout_ms = 500;

        gateway_ = std::make_unique<ejfat_iceoryx::E2sarToIceoryxGateway>(gwConfig);

        // Create subscriber to receive gateway-published events
        subscriber_ = std::make_unique<iox::popo::UntypedSubscriber>(
            iox::capro::ServiceDescription{"Analysis", "Input", "RawEvent"}
        );
    }

    void start() {
        // Register with EJFAT control plane
        gateway_->registerWorker("analysis-app-01");

        // Start gateway (starts receiving)
        auto result = gateway_->start();
        if (!result) {
            throw std::runtime_error("Gateway start failed");
        }

        std::cout << "Gateway started, receiving from EJFAT\n";

        // Start analysis loop
        runAnalysisLoop();
    }

    void stop() {
        running_ = false;
        gateway_->stop();
    }

private:
    void runAnalysisLoop() {
        running_ = true;
        uint64_t eventsProcessed = 0;

        while (running_) {
            // Wait for data from gateway (non-blocking take)
            subscriber_->take()
                .and_then([&](auto& payload) {
                    // Process the event
                    analyzeEvent(payload.data(), payload.size());

                    // Release the payload back to iceoryx
                    subscriber_->release(payload);

                    eventsProcessed++;
                })
                .or_else([](auto& error) {
                    if (error != iox::popo::ChunkReceiveResult::NO_CHUNK_AVAILABLE) {
                        std::cerr << "Receive error\n";
                    }
                });

            // Small sleep if no data
            std::this_thread::sleep_for(std::chrono::milliseconds(1));

            if (eventsProcessed % 1000 == 0 && eventsProcessed > 0) {
                auto metrics = gateway_->getMetrics();
                std::cout << "Processed: " << eventsProcessed
                          << ", Gateway received: " << metrics.messagesReceived << "\n";
            }
        }
    }

    void analyzeEvent(const void* data, size_t size) {
        // Your analysis code here
        // Parse event, run algorithms, produce results
    }

    std::unique_ptr<ejfat_iceoryx::E2sarToIceoryxGateway> gateway_;
    std::unique_ptr<iox::popo::UntypedSubscriber> subscriber_;
    std::atomic<bool> running_{false};
};

int main() {
    AnalysisApplication app;

    signal(SIGINT, [](int) { /* set stop flag */ });

    app.start();
    app.stop();

    return 0;
}
```

---

## Pattern 3: Multiple Subscribers (Fanout)

One gateway publishes to iceoryx, **multiple applications** subscribe to the same data.

```cpp
// App 1: Real-time monitoring
void monitoringApp() {
    iox::runtime::PoshRuntime::initRuntime("Monitor");
    iox::popo::UntypedSubscriber sub({"EJFAT", "Receiver", "Event"});

    while (running) {
        sub.take().and_then([](auto& payload) {
            displayEventSummary(payload);
            sub.release(payload);
        });
    }
}

// App 2: Data archiving
void archivingApp() {
    iox::runtime::PoshRuntime::initRuntime("Archive");
    iox::popo::UntypedSubscriber sub({"EJFAT", "Receiver", "Event"});

    while (running) {
        sub.take().and_then([](auto& payload) {
            writeToStorage(payload);
            sub.release(payload);
        });
    }
}

// App 3: Physics analysis
void analysisApp() {
    iox::runtime::PoshRuntime::initRuntime("Physics");
    iox::popo::UntypedSubscriber sub({"EJFAT", "Receiver", "Event"});

    while (running) {
        sub.take().and_then([](auto& payload) {
            runPhysicsAlgorithms(payload);
            sub.release(payload);
        });
    }
}
```

**All three apps receive the same data (zero-copy) from the single gateway!**

This is a key advantage: the gateway receives once from the network, and iceoryx distributes to all subscribers without additional copies.

---

## Key Characteristics

| Aspect | Behavior |
|--------|----------|
| **Threading** | Runs in separate thread (non-blocking) |
| **Data Copy** | Zero-copy from gateway to iceoryx subscribers |
| **UDP Ports** | Opens port range (e.g., 19522-19525 for 4 threads) |
| **E2SAR Reassembler** | One Reassembler instance, multiple receive threads |
| **Fanout** | Multiple subscribers get same data (iceoryx copies) |
| **Worker Registration** | Required for control plane (load balancing) |

---

# Complete Pipeline Examples

## Example 1: Full Pipeline (Site-to-Site)

```
Site A (Producer)                              Site B (Consumer)
─────────────────                              ─────────────────

[Detector App]                                 [Analysis App 1]
     │                                              ▲
     ▼                                              │
[iceoryx SHM]                                 [iceoryx SHM]
     │                                              ▲
     ▼                                              │
[IceoryxToE2sarGateway]                       [Analysis App 2]
     │                                              ▲
     ▼                                              │
[E2SAR Segmenter]                             [iceoryx SHM]
     │                                              ▲
     │           ┌──────────────┐                   │
     └──────────►│ EJFAT LB     │──────────────────►│
   (UDP)         └──────────────┘          (UDP)    │
                                                     │
                                          [E2SAR Reassembler]
                                                     │
                                                     ▼
                                          [E2sarToIceoryxGateway]
```

### Site A Configuration

```yaml
# config/site_a_sender.yaml
gateway:
  name: "site_a_gateway"

e2sar:
  uri: "ejfat://slac@ejfat-lb.example.com:18347/lb/1?sync=10.1.1.5:12345&data=10.1.1.10:19522"
  segmenter:
    data_id: 100
    event_src_id: 1000
    use_cp: true
    mtu: 9000

iceoryx:
  runtime_name: "site_a_gateway"
  subscriptions:
    - service: "Detector"
      instance: "SLAC"
      event: "RawEvent"

mode:
  type: "iox_to_e2sar"
```

### Site B Configuration

```yaml
# config/site_b_receiver.yaml
gateway:
  name: "site_b_gateway"

e2sar:
  uri: "ejfat://slac@ejfat-lb.example.com:18347/lb/1?sync=10.2.1.5:12345&data=10.2.1.10"
  reassembler:
    data_ip: "10.2.1.10"
    starting_port: 19522
    num_recv_threads: 4
    use_cp: true

iceoryx:
  runtime_name: "site_b_gateway"
  publication:
    service: "EJFAT"
    instance: "Remote"
    event: "Event"

mode:
  type: "e2sar_to_iox"

worker:
  name: "site-b-node-01"
```

---

## Example 2: User Processing Loop

```
┌─────────────────────────────────────────────────────────────┐
│  Receive from EJFAT → Local Processing → Send back to EJFAT │
└─────────────────────────────────────────────────────────────┘

[EJFAT Network]
     │
     ▼
[E2SAR Reassembler]
     │
     ▼
[E2sarToIceoryxGateway] ──► [iceoryx SHM: "Processing/Input/Raw"]
                                     │
                                     ▼
                            [User Processing App]
                                     │
                                     ▼
[IceoryxToE2sarGateway] ◄── [iceoryx SHM: "Processing/Output/Processed"]
     │
     ▼
[E2SAR Segmenter]
     │
     ▼
[EJFAT Network]
```

### Configuration

```yaml
# config/processing_loop.yaml
gateway:
  name: "processing_gateway"

e2sar:
  uri: "ejfat://slac@lb.example.com:18347/lb/1?sync=192.168.1.5:12345&data=192.168.1.10:19522"

  # Inbound reassembler
  reassembler:
    data_ip: "192.168.1.10"
    starting_port: 19522
    num_recv_threads: 4
    use_cp: true

  # Outbound segmenter
  segmenter:
    data_id: 200
    event_src_id: 2000
    use_cp: true

iceoryx:
  runtime_name: "processing_gateway"

  # Publish inbound data here
  publication:
    service: "Processing"
    instance: "Input"
    event: "RawEvent"

  # Subscribe to processed data
  subscriptions:
    - service: "Processing"
      instance: "Output"
      event: "ProcessedEvent"

mode:
  type: "bidirectional"

worker:
  name: "processing-node-01"
```

### User Processing App

```cpp
// user_processing.cpp
#include <iceoryx_posh/popo/subscriber.hpp>
#include <iceoryx_posh/popo/publisher.hpp>
#include <iceoryx_posh/runtime/posh_runtime.hpp>

int main() {
    iox::runtime::PoshRuntime::initRuntime("UserProcessor");

    // Subscribe to incoming raw events
    iox::popo::UntypedSubscriber subscriber({"Processing", "Input", "RawEvent"});

    // Publish processed events
    iox::popo::UntypedPublisher publisher({"Processing", "Output", "ProcessedEvent"});

    while (running) {
        subscriber.take().and_then([&](auto& rawPayload) {
            // Process the event
            auto processedData = processEvent(rawPayload.data(), rawPayload.size());

            // Publish result
            publisher.loan(processedData.size()).and_then([&](auto& sample) {
                std::memcpy(sample.get(), processedData.data(), processedData.size());
                sample.publish();
            });

            subscriber.release(rawPayload);
        });
    }

    return 0;
}
```

---

# Configuration Reference

## Gateway Configuration

```yaml
gateway:
  name: "my_gateway"           # Gateway instance name
  log_level: "INFO"            # DEBUG, INFO, WARNING, ERROR
```

## E2SAR Configuration

```yaml
e2sar:
  # EJFAT URI (required)
  uri: "ejfat://[user]@[lb-host]:[lb-port]/lb/[lb-id]?sync=[sync-host]:[sync-port]&data=[data-host]:[data-port]"

  # Segmenter settings (for IceoryxToE2sarGateway)
  segmenter:
    data_id: 0                 # 16-bit unique identifier for this gateway
    event_src_id: 1            # 32-bit unique event source ID
    use_cp: true               # Use EJFAT control plane
    mtu: 9000                  # MTU size (1500 or 9000 for jumbo frames)
    sync_period_ms: 1000       # Sync message period
    num_send_sockets: 4        # Number of parallel send sockets
    snd_socket_buf_size: 8388608  # Socket buffer size (bytes)
    rate_gbps: 10.0            # Rate limit in Gbps (-1.0 = unlimited)

  # Reassembler settings (for E2sarToIceoryxGateway)
  reassembler:
    data_ip: "192.168.1.10"    # IP address to listen on
    starting_port: 19522       # Starting UDP port
    num_recv_threads: 4        # Number of receive threads
    use_cp: true               # Use EJFAT control plane
    with_lb_header: false      # Expect LB header (true for back-to-back testing)
    event_timeout_ms: 500      # Event reassembly timeout
    rcv_socket_buf_size: 8388608  # Socket buffer size (bytes)
```

## iceoryx Configuration

```yaml
iceoryx:
  runtime_name: "my_gateway"   # iceoryx runtime name (must be unique per process)

  # For IceoryxToE2sarGateway: topics to subscribe to
  subscriptions:
    - service: "DAQ"           # Service name (Group)
      instance: "Camera1"      # Instance name (Instance)
      event: "Frame"           # Event name (Topic)
    - service: "DAQ"
      instance: "Camera2"
      event: "Frame"

  # For E2sarToIceoryxGateway: topic to publish to
  publication:
    service: "EJFAT"           # Service name
    instance: "Receiver"       # Instance name
    event: "Event"             # Event name
```

## Mode Configuration

```yaml
mode:
  type: "iox_to_e2sar"   # Options: iox_to_e2sar, e2sar_to_iox, bidirectional
```

## Worker Registration (for receivers)

```yaml
worker:
  name: "worker-01"      # Worker name for control plane
  weight: 1.0            # Processing power weight (0.0-1.0)
  min_factor: 0.5        # Minimum slot factor
  max_factor: 2.0        # Maximum slot factor
```

---

# Best Practices

## 1. Process Separation

**Recommended**: Run gateways as separate processes from your data producers/consumers.

✅ **Good**:
```
[Detector App] → [iceoryx] → [Gateway Process] → [EJFAT]
```

❌ **Avoid**:
```
[Detector App with embedded gateway] → [EJFAT]
```

**Why**: Isolation, easier debugging, independent restart, clearer resource usage.

---

## 2. Resource Allocation

### CPU Cores
- Use CPU affinity for E2SAR threads (not yet exposed in gateway API, but planned)
- Isolate gateway on dedicated cores if high throughput is needed

### Socket Buffers
```yaml
snd_socket_buf_size: 8388608   # 8 MB minimum
rcv_socket_buf_size: 8388608   # 8 MB minimum
```

For high rates (>10 Gbps), increase to 16-32 MB.

### MTU
```yaml
mtu: 9000  # Use jumbo frames if network supports it
```

---

## 3. Monitoring

Always monitor gateway metrics in production:

```cpp
// In main loop
auto metrics = gateway.getMetrics();
auto e2sar_stats = gateway.getSegmenterStats();  // or getReassemblerStats()

if (metrics.errorCount > 0) {
    logError("Gateway errors detected: " + metrics.lastError);
}

if (e2sar_stats.errCnt > lastErrCnt) {
    logWarning("E2SAR send/receive errors increased");
}
```

---

## 4. Graceful Shutdown

Always call `stop()` before destroying the gateway:

```cpp
void signalHandler(int) {
    g_running = false;
}

// In main()
while (g_running && gateway.isRunning()) {
    // monitor
}

gateway.stop();  // Clean shutdown: stops threads, closes sockets
```

---

## 5. Testing Without EJFAT Hardware

Use back-to-back mode for development/testing:

```yaml
# Sender
e2sar:
  uri: "ejfat://x@127.0.0.1:9999/lb/1?sync=127.0.0.1:12345&data=127.0.0.1:10000"
  segmenter:
    use_cp: false  # No control plane

# Receiver
e2sar:
  uri: "ejfat://x@127.0.0.1:9999/lb/1?data=127.0.0.1"
  reassembler:
    starting_port: 10000
    use_cp: false
    with_lb_header: true  # CRITICAL for back-to-back
```

---

## 6. Error Handling

Check result codes from all operations:

```cpp
auto result = gateway.start();
if (!result) {
    std::cerr << "Error: " << result.error().message << "\n";
    return 1;
}

auto regResult = gateway.registerWorker("node-01");
if (!regResult) {
    std::cerr << "Registration failed: " << regResult.error().message << "\n";
    // Decide whether to continue or exit
}
```

---

## 7. iceoryx Runtime Initialization

**IMPORTANT**: Initialize iceoryx runtime **once per process**:

```cpp
// At application startup, before any iceoryx objects
iox::runtime::PoshRuntime::initRuntime("MyAppName");

// Then create gateways, publishers, subscribers
```

**Do NOT** call `initRuntime()` multiple times in the same process!

---

## 8. Data Ownership

### IceoryxToE2sarGateway
- Gateway **copies** data from iceoryx to E2SAR send buffer
- Original iceoryx sample is released after copy
- No need to hold samples in publisher

### E2sarToIceoryxGateway
- Gateway **loans** iceoryx memory and copies E2SAR data into it
- Published to iceoryx as UntypedPublisher
- Subscribers receive zero-copy access (iceoryx shared memory)

---

## Summary

- **IceoryxToE2sarGateway**: Local → Network (subscribe iceoryx, send EJFAT)
- **E2sarToIceoryxGateway**: Network → Local (receive EJFAT, publish iceoryx)
- **Standalone process**: Recommended for production
- **Embedded**: Useful for tight integration
- **YAML configuration**: External config for flexibility
- **Zero-copy**: iceoryx provides zero-copy local distribution
- **Fanout**: One gateway can serve multiple subscribers

For complete API reference, see the header files in `include/ejfat_iceoryx/`.
