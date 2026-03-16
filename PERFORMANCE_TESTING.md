# Performance Testing Guide

## Overview

The `test_throughput` benchmark measures and compares performance between:
1. **Baseline**: Direct iceoryx communication (publisher → subscriber)
2. **Gateway**: Full pipeline through E2SAR (publisher → gateway → E2SAR → gateway → subscriber)

## Metrics Measured

### Throughput
- **Messages per second** (msg/s)
- **Megabytes per second** (MB/s)
- **Total bytes transferred**

### Latency
- **Minimum latency** (best-case)
- **Average latency** (typical performance)
- **P95 latency** (95th percentile - excludes outliers)
- **P99 latency** (99th percentile - worst 1%)
- **Maximum latency** (worst-case)

### Reliability
- **Message loss rate** (%)
- **Messages sent vs received**

## Test Configuration

### Message Sizes
The test runs with multiple message sizes to characterize performance across workloads:
- **256 bytes**: Small messages (sensor data, control signals)
- **1 KB**: Small data packets
- **4 KB**: Medium data packets (typical network MTU)
- **16 KB**: Large data packets
- **64 KB**: Very large data packets (video frames, large events)

### Test Parameters
- **Messages per size**: 10,000 messages
- **E2SAR MTU**: 9000 bytes (jumbo frames for best performance)
- **Receive buffer**: 16 MB (large buffer to prevent drops)
- **Receive threads**: 2 threads (parallel processing)

## Running the Tests

### Prerequisites
1. **Start iox-roudi**:
   ```bash
   # Terminal 1
   ~/.conan2/p/b/iceor975b2827f031b/b/build/Release/iox-roudi
   ```

2. **Build the tests**:
   ```bash
   cd /Users/yak/Projects/Claude/ejfat_iceoryx
   cmake --build build/build/Release
   ```

### Run Performance Test
```bash
# Terminal 2
./build/build/Release/test_throughput
```

## Understanding the Results

### Sample Output
```
######################################
Testing with 4096 byte messages
######################################

=== Baseline Test: iceoryx Direct ===
Message size: 4096 bytes
Number of messages: 10000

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

=== Gateway Test: iceoryx -> E2SAR -> iceoryx ===
Message size: 4096 bytes
Number of messages: 10000

=== Gateway (iceoryx -> E2SAR -> iceoryx) Results ===
Messages sent:     10000
Messages received: 10000
Duration:          0.62 seconds
Throughput:        16129.03 msg/s
Throughput:        63.18 MB/s

Latency (microseconds):
  Min:  35.20 µs
  Avg:  62.15 µs
  P95:  89.50 µs
  P99:  125.30 µs
  Max:  315.00 µs
Loss rate:         0.00%

=== Comparison (Gateway vs Baseline) ===
Throughput:        72.58% of baseline
Average latency:   245.65% of baseline

Overhead:
  Throughput:      27.42% slower
  Latency:         145.65% higher
```

### Interpreting Results

#### Throughput Overhead
- **Expected overhead**: 20-40% throughput reduction
- **Causes**:
  - UDP packet segmentation/reassembly
  - Network stack traversal (even on localhost)
  - Memory copies between iceoryx and E2SAR
  - Gateway thread scheduling

#### Latency Overhead
- **Expected overhead**: 100-200% latency increase
- **Causes**:
  - E2SAR processing time
  - UDP packet transmission (even on loopback)
  - Additional thread context switches
  - Gateway queueing

#### What's Good Performance?
- **Zero packet loss** (loss rate = 0%)
- **Throughput** > 50% of baseline
- **P99 latency** < 500 µs for small messages
- **Consistent performance** across message sizes

## Performance Optimization

### For Best Throughput
1. **Use jumbo frames**: MTU = 9000 bytes
2. **Increase socket buffers**: rcvSocketBufSize = 16-32 MB
3. **More receive threads**: numRecvThreads = 2-4
4. **Larger messages**: Amortize per-message overhead

### For Best Latency
1. **Smaller MTU**: Reduces packetization overhead
2. **Fewer receive threads**: Reduces context switching
3. **CPU affinity**: Pin threads to specific cores
4. **Real-time scheduling**: Use SCHED_FIFO or SCHED_RR

### Known Performance Factors

#### Message Size Impact
- **Small messages (<1KB)**: Higher per-message overhead, lower throughput
- **Medium messages (1-8KB)**: Good balance
- **Large messages (>16KB)**: Better throughput, higher latency variance

#### System Factors
- **CPU load**: High system load increases latency variance
- **Network stack**: Loopback is much faster than physical network
- **Memory pressure**: Can cause buffer allocation delays

## Comparison with Production Use

### Localhost vs Real Network
- **Localhost**: ~100-500 µs latency, gigabytes/sec throughput
- **1 Gbps network**: ~500-2000 µs latency, ~100 MB/s max
- **10 Gbps network**: ~200-1000 µs latency, ~1 GB/s max
- **EJFAT hardware**: ~100-500 µs latency, 10+ GB/s potential

### Expected Gateway Overhead
On real networks, E2SAR overhead is **less visible** because:
- Network transmission time dominates
- E2SAR's UDP segmentation is optimized for high-speed networks
- Hardware acceleration in EJFAT system

## Advanced Testing

### Custom Test Parameters
Modify `test_throughput.cpp` to test specific scenarios:

```cpp
// Test high-rate small messages
std::vector<size_t> messageSizes = {64, 128, 256};
size_t numMessages = 100000;  // 100k messages

// Test sustained throughput
size_t numMessages = 1000000;  // 1M messages

// Test with send rate limiting
size_t sendIntervalUs = 100;  // 100 µs between messages = 10k msg/s
```

### Monitoring System Resources
While test is running:

```bash
# Monitor CPU usage
top -pid $(pgrep test_throughput)

# Monitor network (even loopback)
netstat -s | grep -i udp

# Monitor iceoryx shared memory
ls -lh /dev/shm/
```

## Troubleshooting

### High Loss Rate
- **Increase receive buffer**: rcvSocketBufSize = 32 MB or higher
- **More receive threads**: numRecvThreads = 4
- **Check system limits**: `ulimit -n` (file descriptors)

### Low Throughput
- **Check CPU usage**: May be CPU-bound
- **Increase MTU**: Use jumbo frames (9000 bytes)
- **Reduce logging**: Debug output slows down test

### High Latency Variance
- **Disable CPU frequency scaling**: Set governor to "performance"
- **Isolate CPUs**: Use `isolcpus` kernel parameter
- **Real-time scheduling**: Requires root permissions

## Performance Goals

Based on design requirements:

| Metric | Target | Excellent |
|--------|--------|-----------|
| Throughput (vs baseline) | >50% | >70% |
| Avg latency | <200 µs | <100 µs |
| P99 latency | <500 µs | <300 µs |
| Loss rate | 0% | 0% |

## Next Steps

After characterizing performance:

1. **Document baseline**: Record results for your hardware
2. **Test real network**: Run tests across physical network
3. **Profile bottlenecks**: Use perf, valgrind, or flamegraphs
4. **Optimize hot paths**: Based on profiling data
5. **Test with EJFAT**: Measure with real EJFAT hardware load balancer

## References

- [iceoryx Performance Guide](https://iceoryx.io/v2.0.2/advanced/performance/)
- [E2SAR Documentation](https://github.com/JeffersonLab/E2SAR)
- [EJFAT Project](https://www.jlab.org/ejfat)
