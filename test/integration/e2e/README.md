# End-to-End Data Integrity Tests

## Overview

The E2E integrity test suite provides comprehensive data integrity verification for the complete ejfat_iceoryx pipeline:

```
App → iceoryx → EJFAT send → EJFAT receive → iceoryx → App
```

Unlike the single-process `test_loopback.cpp`, these tests use **separate processes** for sender and receiver to avoid iceoryx discovery limitations and provide true end-to-end validation.

## Architecture

```
┌─────────────────────────────────────────────────────────────────────┐
│                    Test Driver Process                               │
│  ┌─────────────────────┐          ┌─────────────────────┐           │
│  │IceoryxToE2sarGateway│   UDP    │E2sarToIceoryxGateway│           │
│  │ subscribes to       │─────────▶│ publishes to        │           │
│  │ {"E2E","Source"}    │ localhost│ {"E2E","Sink"}      │           │
│  └─────────────────────┘          └─────────────────────┘           │
└─────────────────────────────────────────────────────────────────────┘
         ▲ iceoryx                           │ iceoryx
         │                                   ▼
┌────────┴────────┐                 ┌────────┴────────┐
│  e2e_sender     │                 │  e2e_receiver   │
│  (separate proc)│                 │  (separate proc)│
│  - Generate     │                 │  - Verify       │
│    patterns     │                 │    patterns     │
│  - Publish      │                 │  - Report       │
└─────────────────┘                 └─────────────────┘
```

## Components

### 1. Common Utilities (`e2e_common.hpp/cpp`)

Shared functionality for pattern generation and verification:

- **Payload Header** (32 bytes):
  ```cpp
  struct E2EPayloadHeader {
      uint64_t magic;          // 0xE2E2E2E2E2E2E2E2
      uint64_t sequence;       // Message sequence number
      uint32_t patternType;    // 1=Sequential, 2=Checksum, 3=Stress
      uint32_t payloadSize;    // Total size including header
      uint64_t timestamp_ns;   // Send time for latency
  };
  ```

- **Pattern Types**:
  - `Sequential`: Each byte = `(sequence * 256 + offset) & 0xFF` - unique per message
  - `Checksum`: Data with CRC64 checksum in last 8 bytes
  - `Stress`: Alternating 0x55/0xAA for bit-flip detection

- **File-based Synchronization**: `waitForFile()`, `touchFile()`

### 2. Sender Process (`e2e_sender`)

Standalone executable that:
- Reads test parameters from `/tmp/e2e_test/params.txt`
- Waits for gateway and receiver readiness
- Publishes messages with known data patterns
- Reports results to `/tmp/e2e_test/sender_results.txt`

### 3. Receiver Process (`e2e_receiver`)

Standalone executable that:
- Reads test parameters
- Subscribes to iceoryx topic `{"E2E", "Sink", "Data"}`
- Signals readiness via `/tmp/e2e_test/receiver_ready`
- Verifies each message byte-by-byte
- Reports detailed results to `/tmp/e2e_test/receiver_results.txt`

### 4. Test Driver (`test_e2e_integrity`)

GoogleTest-based orchestrator that:
- Sets up both gateways in-process
- Forks sender and receiver processes
- Collects and validates results
- Provides clear pass/fail diagnostics

## Test Scenarios

| Test Name | Size | Count | Pattern | Purpose |
|-----------|------|-------|---------|---------|
| SingleMessage_256B | 256B | 1 | Sequential | Basic integrity |
| SingleMessage_4KB | 4KB | 1 | Sequential | Medium message |
| SingleMessage_64KB | 64KB | 1 | Sequential | Multi-segment |
| Burst_100Messages | 256B | 100 | Sequential | Burst handling |
| OrderingVerification | 1KB | 50 | Sequential | Sequence ordering |
| MultipleSizes_Checksum | 2KB | 20 | Checksum | CRC verification |
| StressPattern | 1KB | 50 | Stress | Bit-flip detection |

## Running Tests

### Prerequisites

1. **Start RouDi** (iceoryx daemon):
   ```bash
   ~/.conan2/p/b/iceor*/b/build/Release/iox-roudi
   ```
   Or use the convenience script if available.

2. **Build the tests**:
   ```bash
   cmake --build build/build/Release
   ```

### Run All E2E Tests

```bash
./build/build/Release/test_e2e_integrity
```

### Run Specific Test

```bash
./build/build/Release/test_e2e_integrity --gtest_filter=E2EIntegrityTest.Burst_100Messages
```

### Expected Output

```
=== E2E Test: Burst_100Messages ===
[Gateway] Starting outbound gateway...
[Gateway] Starting inbound gateway...
[Gateway] Both gateways started successfully
[Sender] Test: Burst_100Messages, Size: 256, Count: 100
[Sender] Waiting for gateway...
[Sender] Waiting for receiver...
[Receiver] Test: Burst_100Messages, Size: 256, Count: 100
[Receiver] Waiting for gateway...
[Receiver] Subscribed, signaling ready...
[Sync] Receiver ready
[Sender] Subscriber connected, starting send...
[Sync] Sender started
[Sender] Sent 100 messages (25600 bytes) in 0.123 seconds
[Receiver] Received 100, Verified 100, Failed 0 (25600 bytes) in 0.125 seconds
[Results] Sent: 100, Received: 100, Verified: 100, Failed: 0
[Metrics] Outbound forwarded: 100, Inbound forwarded: 100
[PASSED] All 25600 bytes verified across 100 messages
```

## Synchronization Protocol

1. Test driver writes `/tmp/e2e_test/params.txt`
2. Test driver starts gateways, writes `gateway_ready`
3. Fork receiver → waits for gateway, subscribes, writes `receiver_ready`
4. Fork sender → waits for `receiver_ready`, publishes messages
5. Sender completes → writes `sender_results.txt`
6. Receiver completes → writes `receiver_results.txt`
7. Test driver validates results and asserts expectations

## Verification Strategy

For each received message:
1. Check magic number = `0xE2E2E2E2E2E2E2E2`
2. Check size matches expected
3. Check sequence is expected (detect ordering issues/duplicates)
4. Verify data bytes match pattern
5. Record first error offset and values for diagnostics

## Gateway Configuration

```cpp
// Outbound (iceoryx → E2SAR)
outConfig.ejfatUri = "ejfat://e2e@127.0.0.1:9999/lb/1?sync=127.0.0.1:12345&data=127.0.0.1:10000";
outConfig.dataId = 0xE2E2;
outConfig.useCP = false;
outConfig.subscriptions = {{"E2E", "Source", "Data"}};

// Inbound (E2SAR → iceoryx)
inConfig.withLBHeader = true;  // CRITICAL for back-to-back
inConfig.dataIp = "127.0.0.1";
inConfig.startingPort = 10000;
inConfig.publication = {"E2E", "Sink", "Data"};
```

## Troubleshooting

### No messages received

- Verify RouDi is running
- Check gateway startup logs for errors
- Ensure no firewall blocking localhost UDP

### Verification failures

- Check first error message for offset and values
- Pattern type mismatches indicate corrupted header
- Single-byte errors may indicate network issues
- Systematic errors suggest pattern generation bug

### Timeout waiting for files

- Check `/tmp/e2e_test/` directory exists
- Verify sender/receiver executables have correct paths
- Increase timeout in `e2e_common.cpp` if needed

## Files

- `e2e_common.hpp/cpp` - Shared utilities
- `e2e_sender.cpp` - Sender process
- `e2e_receiver.cpp` - Receiver process
- `test_e2e_integrity.cpp` - GoogleTest driver
- `README.md` - This file

## Adding New Tests

To add a new test scenario:

1. Add a new `TEST_F` in `test_e2e_integrity.cpp`:
   ```cpp
   TEST_F(E2EIntegrityTest, MyNewTest) {
       runE2ETest("MyNewTest", messageSize, count, pattern);
   }
   ```

2. Rebuild and run:
   ```bash
   cmake --build build/build/Release
   ./build/build/Release/test_e2e_integrity --gtest_filter=E2EIntegrityTest.MyNewTest
   ```
