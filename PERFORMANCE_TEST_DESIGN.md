# Performance Test Design

## Objective

Measure and compare throughput and latency between:
1. **Direct iceoryx** (baseline - zero-copy shared memory)
2. **iceoryx + E2SAR gateway** (full pipeline with UDP networking)

## Test Architecture

### Baseline Test (iceoryx Direct)
```
┌───────────┐         iceoryx          ┌────────────┐
│ Publisher │────► Shared Memory ────►│ Subscriber │
└───────────┘      (zero-copy)        └────────────┘
```

**Characteristics:**
- Zero-copy shared memory transfer
- Minimal latency (~10-50 µs)
- Very high throughput (GB/s)
- Best-case performance

### Gateway Test (Full Pipeline)
```
┌───────────┐   iceoryx   ┌──────────┐   E2SAR    ┌─────────┐
│ Publisher │────────────►│ Outbound │──────────►│ Network │
└───────────┘             │ Gateway  │ Segmenter │   UDP   │
                          └──────────┘           └─────────┘
                                                       │
                                                       ▼
┌────────────┐  iceoryx   ┌──────────┐  E2SAR    ┌─────────┐
│ Subscriber │◄───────────│ Inbound  │◄─────────│ Network │
└────────────┘            │ Gateway  │Reassembler│   UDP   │
                          └──────────┘           └─────────┘
```

**Processing Steps:**
1. Publisher loans memory from iceoryx
2. Publisher writes timestamped data + sequence number
3. Outbound gateway receives via iceoryx subscription
4. E2SAR Segmenter fragments data into UDP packets (if needed)
5. UDP packets sent to localhost (127.0.0.1)
6. E2SAR Reassembler receives UDP packets
7. E2SAR Reassembler reconstructs complete event
8. Inbound gateway receives reconstructed event
9. Inbound gateway publishes to iceoryx
10. Subscriber receives and measures latency

**Overhead Sources:**
- Memory copies (iceoryx → E2SAR, E2SAR → iceoryx)
- UDP packet processing (even on localhost)
- E2SAR segmentation/reassembly CPU time
- Thread context switches (gateway worker threads)
- Socket buffer management

## Payload Design

### Timestamped Payload Structure
```cpp
struct TimestampedPayload {
    uint64_t timestamp_ns;  // Nanosecond timestamp from sender
    uint64_t sequence;      // Message sequence number
    uint8_t data[0];        // Variable-length data
};
```

**Features:**
- **High-resolution timing**: Nanosecond precision using `std::chrono::steady_clock`
- **Loss detection**: Sequence numbers detect dropped messages
- **Data integrity**: Test pattern fills remaining bytes
- **Minimal overhead**: 16 bytes header

## Test Parameters

### Message Sizes
| Size | Use Case | Expected Behavior |
|------|----------|-------------------|
| 256 B | Small sensor data, control signals | High message rate, low per-msg efficiency |
| 1 KB | Small data packets | Good balance |
| 4 KB | Typical network MTU | Optimal for most networks |
| 16 KB | Large events | Better amortization of overhead |
| 64 KB | Video frames, large events | Best throughput, some fragmentation |

### Volume
- **Messages per size**: 10,000
- **Total duration**: ~30-60 seconds
- **Total data**: ~850 MB

### E2SAR Configuration (Optimized)
```cpp
outConfig.mtu = 9000;                    // Jumbo frames
outConfig.numRecvThreads = 2;             // Parallel processing
inConfig.rcvSocketBufSize = 16*1024*1024; // 16 MB buffer
```

## Metrics Collected

### Throughput Metrics
1. **Messages per second** (msg/s)
   - Total messages / duration
   - Primary performance indicator

2. **Megabytes per second** (MB/s)
   - Total bytes / duration / 1024²
   - Real-world data rate

### Latency Metrics
For each message, measure: `receive_time - send_time`

1. **Minimum latency** (µs) - Best case
2. **Average latency** (µs) - Typical performance
3. **P95 latency** (µs) - 95th percentile (filters outliers)
4. **P99 latency** (µs) - 99th percentile (worst 1%)
5. **Maximum latency** (µs) - Worst case

### Reliability Metrics
1. **Message loss rate** (%)
   - `(sent - received) / sent * 100`
   - Should be 0% for localhost

2. **Gateway metrics**
   - Messages received at each gateway
   - Messages forwarded by each gateway
   - Messages dropped by each gateway

## Statistical Analysis

### Comparison Calculation
```cpp
throughputRatio = gateway.msgPerSec() / baseline.msgPerSec()
latencyRatio = gateway.avgLatency() / baseline.avgLatency()

throughputOverhead = (1 - throughputRatio) * 100  // % slower
latencyOverhead = (latencyRatio - 1) * 100        // % higher
```

### Expected Results

#### Good Performance
- **Throughput**: 50-80% of baseline
- **Latency overhead**: 100-200% (2-3x slower)
- **Loss rate**: 0%

#### Concerning Performance
- **Throughput**: <50% of baseline
- **Latency overhead**: >300% (>4x slower)
- **Loss rate**: >0.1%

## Implementation Details

### Thread Safety
- **Publisher thread**: Main thread, sends timestamped messages
- **Subscriber thread**: Separate thread, receives and records latencies
- **Gateway threads**: Two gateways with internal worker threads

### Synchronization
```cpp
std::atomic<bool> receiverDone{false};

// Sender waits for receiver
while (!receiverDone.load()) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
}
```

### Timeout Protection
30-second timeout prevents hanging if messages lost:
```cpp
if (duration_cast<seconds>(now - waitStart).count() > 30) {
    std::cerr << "Timeout waiting for messages\n";
    break;
}
```

## Running the Tests

### Quick Start
```bash
./run_performance_test.sh
```

The script automatically:
1. Checks for `test_throughput` executable
2. Starts `iox-roudi` if not running
3. Runs all test scenarios
4. Stops `iox-roudi` on exit (if started by script)

### Manual Execution
```bash
# Terminal 1: Start RouDi
~/.conan2/p/b/iceor975b2827f031b/b/build/Release/iox-roudi

# Terminal 2: Run test
./build/build/Release/test_throughput
```

## Output Format

### Per-Test Results
```
=== Baseline (iceoryx direct) Results ===
Messages sent:     10000
Messages received: 10000
Duration:          0.45 seconds
Throughput:        22222.22 msg/s
Throughput:        87.15 MB/s

Latency (microseconds):
  Min:  12.50 µs
  Avg:  25.30 µs
  P95:  35.20 µs
  P99:  48.10 µs
  Max:  125.00 µs
Loss rate:         0.00%
```

### Comparison Summary
```
=== Comparison (Gateway vs Baseline) ===
Throughput:        72.58% of baseline
Average latency:   245.65% of baseline

Overhead:
  Throughput:      27.42% slower
  Latency:         145.65% higher
```

## Performance Optimization Opportunities

### Identified from Test Results

1. **High latency variance?**
   - Enable CPU pinning
   - Use real-time scheduling

2. **Low throughput for large messages?**
   - Increase MTU (jumbo frames)
   - More send sockets in E2SAR

3. **Packet loss?**
   - Increase socket buffers
   - More receive threads
   - Check system UDP limits

## Future Enhancements

### Planned Additions
1. **CPU usage monitoring** - Track CPU consumption per component
2. **Memory bandwidth** - Measure memory subsystem utilization
3. **Jitter analysis** - Characterize latency variance over time
4. **Multi-publisher** - Test scaling with multiple data sources
5. **Long-duration tests** - Run for hours to detect memory leaks

### Advanced Scenarios
1. **Rate limiting** - Test with controlled send rates
2. **Burst traffic** - Simulate bursty data patterns
3. **Mixed message sizes** - Realistic workload simulation
4. **Cross-network** - Test over real network (not localhost)

## Validation Criteria

### Test Passes If:
- ✅ Zero message loss (loss rate = 0%)
- ✅ Gateway throughput > 50% of baseline
- ✅ P99 latency < 500 µs for small messages
- ✅ All gateway metrics consistent (sent = forwarded)

### Test Fails If:
- ❌ Any message loss
- ❌ Gateway throughput < 30% of baseline
- ❌ Excessive latency (>1ms average for localhost)
- ❌ Gateway drops messages (dropped > 0)

## References

- **Test Code**: `test/performance/test_throughput.cpp`
- **Documentation**: `PERFORMANCE_TESTING.md`
- **Run Script**: `run_performance_test.sh`
- **CMake**: `CMakeLists.txt` (test_throughput target)

## Summary

This performance test provides:
- **Quantitative comparison** between direct iceoryx and E2SAR gateway
- **Latency distribution** analysis (not just averages)
- **Scalability insights** across message sizes
- **Automated execution** via helper script
- **Reproducible results** with fixed test parameters

The design focuses on **real-world relevance** by testing typical message sizes and measuring metrics that matter for production deployment (P95/P99 latency, throughput under load, loss rate).
