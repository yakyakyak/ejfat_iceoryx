# Multi-Pipeline Configuration: E2SAR → iceoryx (2 copies) → E2SAR

This document explains how to configure a pipeline where data arrives via E2SAR, gets distributed locally via iceoryx to multiple consumers, and each consumer sends their processed data back out via separate E2SAR pipelines.

---

## Architecture Overview

```
                    ┌─────────────────────────────────────────┐
                    │         Inbound from EJFAT              │
                    └─────────────────────────────────────────┘
                                      │
                                      ▼
                          [E2SAR Reassembler]
                                      │
                                      ▼
                       [E2sarToIceoryxGateway]
                                      │
                                      ▼
                   [iceoryx: "Input/Main/RawEvent"]
                                      │
                    ┌─────────────────┴─────────────────┐
                    │                                   │
                    ▼                                   ▼
          [User Processing App 1]           [User Processing App 2]
                    │                                   │
                    ▼                                   ▼
     [iceoryx: "Output/Stream1/Event"]   [iceoryx: "Output/Stream2/Event"]
                    │                                   │
                    ▼                                   ▼
        [IceoryxToE2sarGateway #1]         [IceoryxToE2sarGateway #2]
                    │                                   │
                    ▼                                   ▼
          [E2SAR Segmenter #1]               [E2SAR Segmenter #2]
                    │                                   │
                    ▼                                   ▼
          [EJFAT Destination 1]              [EJFAT Destination 2]
```

**Key Points:**
- **1 inbound gateway** receives from EJFAT
- **2 user apps** subscribe to the same iceoryx topic (zero-copy fanout)
- **2 outbound gateways** send to different EJFAT destinations
- Each processing app can transform the data independently

---

## Configuration Files

### 1. Inbound Gateway Configuration

**File**: `config/inbound_receiver.yaml`

```yaml
gateway:
  name: "inbound_receiver"
  log_level: "INFO"

e2sar:
  # Receive from EJFAT LB
  uri: "ejfat://slac@lb-in.example.com:18347/lb/1?sync=192.168.1.5:12345&data=192.168.1.10"

  reassembler:
    data_ip: "192.168.1.10"          # This node's IP
    starting_port: 19522             # Port range: 19522-19525
    num_recv_threads: 4
    use_cp: true
    with_lb_header: false
    event_timeout_ms: 500
    rcv_socket_buf_size: 8388608

iceoryx:
  runtime_name: "inbound_receiver"

  # Publish to this shared topic
  publication:
    service: "Input"
    instance: "Main"
    event: "RawEvent"
    history_capacity: 10

mode:
  type: "e2sar_to_iox"

worker:
  name: "receiver-node-01"
  weight: 1.0
```

---

### 2. Outbound Gateway #1 Configuration

**File**: `config/outbound_stream1.yaml`

```yaml
gateway:
  name: "outbound_stream1"
  log_level: "INFO"

e2sar:
  # Send to EJFAT destination 1
  uri: "ejfat://slac@lb-out1.example.com:18347/lb/10?sync=192.168.2.5:12345&data=192.168.2.10:20000"

  segmenter:
    data_id: 100                     # Unique ID for stream 1
    event_src_id: 1000
    use_cp: true
    mtu: 9000
    num_send_sockets: 4
    snd_socket_buf_size: 8388608
    rate_gbps: 10.0

iceoryx:
  runtime_name: "outbound_stream1"

  # Subscribe to processing output from App 1
  subscriptions:
    - service: "Output"
      instance: "Stream1"
      event: "Event"

mode:
  type: "iox_to_e2sar"
```

---

### 3. Outbound Gateway #2 Configuration

**File**: `config/outbound_stream2.yaml`

```yaml
gateway:
  name: "outbound_stream2"
  log_level: "INFO"

e2sar:
  # Send to EJFAT destination 2
  uri: "ejfat://slac@lb-out2.example.com:18347/lb/20?sync=192.168.3.5:12345&data=192.168.3.10:20000"

  segmenter:
    data_id: 200                     # Unique ID for stream 2
    event_src_id: 2000
    use_cp: true
    mtu: 9000
    num_send_sockets: 4
    snd_socket_buf_size: 8388608
    rate_gbps: 10.0

iceoryx:
  runtime_name: "outbound_stream2"

  # Subscribe to processing output from App 2
  subscriptions:
    - service: "Output"
      instance: "Stream2"
      event: "Event"

mode:
  type: "iox_to_e2sar"
```

---

## User Processing Applications

### Processing App 1 (Stream 1)

```cpp
// processing_app1.cpp
#include <iceoryx_posh/popo/subscriber.hpp>
#include <iceoryx_posh/popo/publisher.hpp>
#include <iceoryx_posh/runtime/posh_runtime.hpp>

int main() {
    // Initialize iceoryx
    iox::runtime::PoshRuntime::initRuntime("ProcessingApp1");

    // Subscribe to inbound data
    iox::popo::UntypedSubscriber subscriber({"Input", "Main", "RawEvent"});

    // Publish processed data to Stream1
    iox::popo::UntypedPublisher publisher({"Output", "Stream1", "Event"});

    std::cout << "Processing App 1 running...\n";

    while (running) {
        subscriber.take().and_then([&](auto& rawPayload) {
            // Process event for stream 1
            // Example: apply filter A, calibration X
            auto processedData = applyStream1Processing(
                rawPayload.data(),
                rawPayload.size()
            );

            // Publish to output topic
            publisher.loan(processedData.size()).and_then([&](auto& sample) {
                std::memcpy(sample.get(), processedData.data(), processedData.size());
                sample.publish();
            });

            subscriber.release(rawPayload);
        });
    }

    return 0;
}

std::vector<uint8_t> applyStream1Processing(const void* data, size_t size) {
    // Your processing logic for stream 1
    // Example: extract channel 1-10, apply calibration A
    std::vector<uint8_t> result(size);
    std::memcpy(result.data(), data, size);
    // ... apply transformations ...
    return result;
}
```

### Processing App 2 (Stream 2)

```cpp
// processing_app2.cpp
#include <iceoryx_posh/popo/subscriber.hpp>
#include <iceoryx_posh/popo/publisher.hpp>
#include <iceoryx_posh/runtime/posh_runtime.hpp>

int main() {
    // Initialize iceoryx
    iox::runtime::PoshRuntime::initRuntime("ProcessingApp2");

    // Subscribe to SAME inbound data as App 1
    iox::popo::UntypedSubscriber subscriber({"Input", "Main", "RawEvent"});

    // Publish processed data to Stream2
    iox::popo::UntypedPublisher publisher({"Output", "Stream2", "Event"});

    std::cout << "Processing App 2 running...\n";

    while (running) {
        subscriber.take().and_then([&](auto& rawPayload) {
            // Process event for stream 2 (different from stream 1)
            // Example: apply filter B, calibration Y
            auto processedData = applyStream2Processing(
                rawPayload.data(),
                rawPayload.size()
            );

            // Publish to output topic
            publisher.loan(processedData.size()).and_then([&](auto& sample) {
                std::memcpy(sample.get(), processedData.data(), processedData.size());
                sample.publish();
            });

            subscriber.release(rawPayload);
        });
    }

    return 0;
}

std::vector<uint8_t> applyStream2Processing(const void* data, size_t size) {
    // Your processing logic for stream 2
    // Example: extract channel 11-20, apply calibration B
    std::vector<uint8_t> result(size);
    std::memcpy(result.data(), data, size);
    // ... apply different transformations ...
    return result;
}
```

---

## Deployment and Execution

### Step-by-Step Startup

```bash
# Terminal 1: Start RouDi (iceoryx middleware daemon)
iox-roudi

# Terminal 2: Start inbound receiver gateway
./e2sar_to_iox_gw config/inbound_receiver.yaml

# Terminal 3: Start processing app 1
./processing_app1

# Terminal 4: Start processing app 2
./processing_app2

# Terminal 5: Start outbound gateway 1
./iox_to_e2sar_gw config/outbound_stream1.yaml

# Terminal 6: Start outbound gateway 2
./iox_to_e2sar_gw config/outbound_stream2.yaml
```

### Data Flow

1. **Events arrive** from EJFAT network via E2SAR Reassembler
2. **Inbound gateway** publishes to `Input/Main/RawEvent`
3. **Both processing apps** subscribe to `Input/Main/RawEvent` (zero-copy fanout)
4. **App 1** processes and publishes to `Output/Stream1/Event`
5. **App 2** processes and publishes to `Output/Stream2/Event`
6. **Outbound gateway 1** forwards `Output/Stream1/Event` to EJFAT destination 1
7. **Outbound gateway 2** forwards `Output/Stream2/Event` to EJFAT destination 2

---

## Alternative Pattern: Simple Replication

If you want to send the **same data** to two different EJFAT destinations without processing:

```
[E2SAR Reassembler]
        │
        ▼
[E2sarToIceoryxGateway]
        │
        ▼
[iceoryx: "Replicate/Input/Event"]
        │
        ├─→ [IceoryxToE2sarGateway #1] → [EJFAT Dest 1]
        │
        └─→ [IceoryxToE2sarGateway #2] → [EJFAT Dest 2]
```

### Simplified Configuration

**Inbound**: `config/inbound_replicator.yaml`
```yaml
gateway:
  name: "inbound_replicator"

e2sar:
  uri: "ejfat://slac@lb-in.example.com:18347/lb/1?sync=...&data=..."
  reassembler:
    data_ip: "192.168.1.10"
    starting_port: 19522
    num_recv_threads: 4
    use_cp: true

iceoryx:
  runtime_name: "inbound_replicator"
  publication:
    service: "Replicate"
    instance: "Input"
    event: "Event"

mode:
  type: "e2sar_to_iox"

worker:
  name: "replicator-node"
```

**Outbound #1**: `config/outbound_replica1.yaml`
```yaml
gateway:
  name: "outbound_replica1"

e2sar:
  uri: "ejfat://slac@lb-out1.example.com:18347/lb/10?sync=...&data=..."
  segmenter:
    data_id: 100
    event_src_id: 1000
    use_cp: true

iceoryx:
  runtime_name: "outbound_replica1"
  subscriptions:
    - service: "Replicate"
      instance: "Input"
      event: "Event"

mode:
  type: "iox_to_e2sar"
```

**Outbound #2**: `config/outbound_replica2.yaml`
```yaml
gateway:
  name: "outbound_replica2"

e2sar:
  uri: "ejfat://slac@lb-out2.example.com:18347/lb/20?sync=...&data=..."
  segmenter:
    data_id: 200
    event_src_id: 2000
    use_cp: true

iceoryx:
  runtime_name: "outbound_replica2"
  subscriptions:
    - service: "Replicate"
      instance: "Input"
      event: "Event"

mode:
  type: "iox_to_e2sar"
```

### Execution (No Processing Apps Needed)

```bash
# Terminal 1: RouDi
iox-roudi

# Terminal 2: Inbound gateway
./e2sar_to_iox_gw config/inbound_replicator.yaml

# Terminal 3: Outbound gateway 1
./iox_to_e2sar_gw config/outbound_replica1.yaml

# Terminal 4: Outbound gateway 2
./iox_to_e2sar_gw config/outbound_replica2.yaml
```

Both outbound gateways subscribe to the **same iceoryx topic** and independently forward to different EJFAT destinations!

---

## Advanced: All-in-One Configuration File

If you prefer a single YAML with multiple gateway instances defined:

**File**: `config/multi_pipeline.yaml`

```yaml
# Multi-pipeline configuration
---

# Inbound receiver
inbound:
  gateway:
    name: "inbound_receiver"
    log_level: "INFO"

  e2sar:
    uri: "ejfat://slac@lb-in.example.com:18347/lb/1?sync=192.168.1.5:12345&data=192.168.1.10"
    reassembler:
      data_ip: "192.168.1.10"
      starting_port: 19522
      num_recv_threads: 4
      use_cp: true

  iceoryx:
    runtime_name: "inbound_receiver"
    publication:
      service: "Input"
      instance: "Main"
      event: "RawEvent"

  worker:
    name: "receiver-node-01"

# Outbound senders
outbound:
  - gateway:
      name: "outbound_stream1"
      log_level: "INFO"

    e2sar:
      uri: "ejfat://slac@lb-out1.example.com:18347/lb/10?sync=...&data=..."
      segmenter:
        data_id: 100
        event_src_id: 1000
        use_cp: true

    iceoryx:
      runtime_name: "outbound_stream1"
      subscriptions:
        - service: "Output"
          instance: "Stream1"
          event: "Event"

  - gateway:
      name: "outbound_stream2"
      log_level: "INFO"

    e2sar:
      uri: "ejfat://slac@lb-out2.example.com:18347/lb/20?sync=...&data=..."
      segmenter:
        data_id: 200
        event_src_id: 2000
        use_cp: true

    iceoryx:
      runtime_name: "outbound_stream2"
      subscriptions:
        - service: "Output"
          instance: "Stream2"
          event: "Event"
```

---

## Key Configuration Points

### 1. Unique data_id and event_src_id

Each outbound E2SAR Segmenter **must have unique IDs**:

```yaml
# Outbound 1
segmenter:
  data_id: 100         # Unique
  event_src_id: 1000   # Unique

# Outbound 2
segmenter:
  data_id: 200         # Different!
  event_src_id: 2000   # Different!
```

### 2. Unique runtime_name per Gateway

Each gateway process needs a unique iceoryx runtime name:

```yaml
# Inbound gateway
iceoryx:
  runtime_name: "inbound_receiver"

# Outbound gateway 1
iceoryx:
  runtime_name: "outbound_stream1"

# Outbound gateway 2
iceoryx:
  runtime_name: "outbound_stream2"
```

### 3. Port Ranges

If all gateways run on the **same machine**, ensure port ranges don't overlap:

```yaml
# Inbound (uses ports 19522-19525)
reassembler:
  starting_port: 19522
  num_recv_threads: 4

# If you had another inbound gateway, use different ports:
reassembler:
  starting_port: 19530
  num_recv_threads: 4
```

### 4. Different EJFAT URIs for Output

Send to different load balancers or different LB IDs:

```yaml
# Output 1
uri: "ejfat://slac@lb-out1.example.com:18347/lb/10?..."

# Output 2
uri: "ejfat://slac@lb-out2.example.com:18347/lb/20?..."
#                                           ^^^^^^ Different LB ID
```

---

## Monitoring

Monitor all gateways independently:

```cpp
// monitoring_dashboard.cpp
#include <ejfat_iceoryx/gateway/IceoryxToE2sarGateway.hpp>
#include <ejfat_iceoryx/gateway/E2sarToIceoryxGateway.hpp>

void monitorPipeline() {
    // Connect to each gateway's metrics endpoint (if exposed via shared memory or API)

    while (running) {
        std::cout << "=== Pipeline Status ===\n";

        std::cout << "Inbound:\n";
        std::cout << "  Received: " << inbound_metrics.messagesReceived << "\n";
        std::cout << "  Forwarded: " << inbound_metrics.messagesForwarded << "\n";

        std::cout << "Stream 1:\n";
        std::cout << "  Forwarded: " << stream1_metrics.messagesForwarded << "\n";

        std::cout << "Stream 2:\n";
        std::cout << "  Forwarded: " << stream2_metrics.messagesForwarded << "\n";

        std::this_thread::sleep_for(std::chrono::seconds(5));
    }
}
```

---

## Summary

**To configure E2SAR → iceoryx (2 copies) → E2SAR:**

1. **1 inbound gateway** receives from EJFAT, publishes to 1 iceoryx topic
2. **2 subscriber apps** subscribe to that topic (zero-copy fanout)
3. **Each app** processes and publishes to its own iceoryx output topic
4. **2 outbound gateways** subscribe to different output topics, send to different EJFAT destinations

**Configuration essentials:**
- Unique `data_id` and `event_src_id` for each E2SAR Segmenter
- Unique `runtime_name` for each gateway process
- Same iceoryx topic for fanout (multiple subscribers)
- Different iceoryx topics for outputs (one per stream)

This pattern enables **parallel processing pipelines** from a single input stream!
