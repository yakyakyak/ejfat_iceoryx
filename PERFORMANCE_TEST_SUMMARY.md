# Performance Test - Quick Summary

## What Was Created

### 1. Comprehensive Performance Test (`test/performance/test_throughput.cpp`)
A complete benchmark that measures and compares:

**Baseline Test**: Direct iceoryx communication (zero-copy shared memory)
- Publisher → iceoryx → Subscriber
- Best-case performance

**Gateway Test**: Full E2SAR pipeline
- Publisher → iceoryx → Gateway → E2SAR Segmenter → UDP → E2SAR Reassembler → Gateway → iceoryx → Subscriber
- Real-world performance with networking overhead

### 2. Metrics Measured

#### Throughput
- Messages per second (msg/s)
- Megabytes per second (MB/s)

#### Latency Distribution
- Minimum, Average, P95, P99, Maximum (microseconds)

#### Reliability
- Message loss rate (%)
- Gateway forwarding statistics

### 3. Test Configuration

**Message Sizes**: 256B, 1KB, 4KB, 16KB, 64KB
**Messages per size**: 10,000
**Timestamped payloads**: Nanosecond-precision latency measurement
**Optimized E2SAR**: Jumbo frames (9KB MTU), large buffers, parallel threads

### 4. Helper Script (`run_performance_test.sh`)
Automated test runner that:
- Checks if test is built
- Starts `iox-roudi` automatically if needed
- Runs complete test suite
- Cleans up on exit

### 5. Documentation

**PERFORMANCE_TESTING.md**: User guide
- How to run tests
- How to interpret results
- Performance optimization tips
- Troubleshooting

**PERFORMANCE_TEST_DESIGN.md**: Technical design
- Test architecture
- Metrics collection methods
- Statistical analysis
- Implementation details

## Quick Start

### Run the Performance Test
```bash
cd /Users/yak/Projects/Claude/ejfat_iceoryx

# Option 1: Use helper script (recommended)
./run_performance_test.sh

# Option 2: Manual execution
# Terminal 1:
~/.conan2/p/b/iceor975b2827f031b/b/build/Release/iox-roudi

# Terminal 2:
./build/build/Release/test_throughput
```

### Expected Runtime
- **Total time**: ~2-3 minutes
- **5 message sizes** × (baseline + gateway) = 10 test scenarios
- **100,000 total messages** sent

## What to Expect

### Sample Results (Approximate)

| Message Size | Baseline Throughput | Gateway Throughput | Gateway % of Baseline |
|--------------|--------------------|--------------------|----------------------|
| 256 B        | ~30k msg/s         | ~20k msg/s         | ~65%                 |
| 1 KB         | ~25k msg/s         | ~18k msg/s         | ~70%                 |
| 4 KB         | ~22k msg/s         | ~16k msg/s         | ~73%                 |
| 16 KB        | ~15k msg/s         | ~12k msg/s         | ~80%                 |
| 64 KB        | ~8k msg/s          | ~6k msg/s          | ~75%                 |

**Note**: Actual results vary by hardware. These are rough estimates for a modern laptop.

### Latency Expectations

| Scenario | Average Latency | P99 Latency |
|----------|----------------|-------------|
| Baseline | 20-50 µs       | 50-150 µs   |
| Gateway  | 50-150 µs      | 150-500 µs  |

**Overhead**: Gateway latency is typically **2-3x higher** than baseline due to UDP processing and memory copies.

## Interpreting Results

### ✅ Good Performance
- **Throughput**: Gateway achieves 50-80% of baseline
- **Latency**: P99 < 500 µs
- **Loss rate**: 0%

### ⚠️ Needs Investigation
- **Throughput**: Gateway <50% of baseline
- **Latency**: P99 > 1000 µs (1 ms)
- **Loss rate**: >0%

### 🔍 What Overhead Means

**27% throughput overhead** means:
- Baseline: 100 MB/s
- Gateway: 73 MB/s
- Cost: 27 MB/s lost to UDP processing

**145% latency overhead** means:
- Baseline: 25 µs
- Gateway: 61 µs (= 25 µs × 2.45)
- Cost: 36 µs added for network stack

## Why This Matters

### Production Context

On **localhost** (this test):
- Network overhead is **artificially low** (loopback has no real network)
- Results show **best-case gateway performance**
- Overhead is mostly from E2SAR processing + memory copies

On **real network** (production):
- Network transmission time dominates (hundreds of µs to ms)
- E2SAR overhead becomes **less significant** relative to network
- Gateway overhead may be <10% of total latency

### Example: 10 Gbps Network
- **Network latency**: ~500 µs (real network)
- **E2SAR overhead**: ~50 µs (from this test)
- **Total overhead**: ~10% (much less visible than on localhost)

### Key Insight
The performance test **overestimates** overhead because localhost is unrealistically fast. In production, E2SAR's overhead is less significant.

## Next Steps

### 1. Establish Baseline
Run test on your hardware and record results as baseline for future comparisons.

### 2. Test Real Network
Run tests across physical network to measure real-world performance.

### 3. Optimize if Needed
If performance is below expectations:
- Increase socket buffers
- Use more receive threads
- Enable jumbo frames on network
- Profile with perf or valgrind

### 4. Test with EJFAT Hardware
Measure performance with real EJFAT load balancer for complete system validation.

## Files Created

```
ejfat_iceoryx/
├── test/performance/
│   └── test_throughput.cpp          # Performance test implementation
├── run_performance_test.sh          # Helper script to run tests
├── PERFORMANCE_TESTING.md           # User guide
├── PERFORMANCE_TEST_DESIGN.md       # Technical design doc
└── PERFORMANCE_TEST_SUMMARY.md      # This file
```

## Build Integration

Performance test is built automatically:
```bash
cmake --build build/build/Release
```

Creates executable: `build/build/Release/test_throughput`

---

## Summary

You now have:
- ✅ **Comprehensive performance benchmark** measuring throughput, latency, and reliability
- ✅ **Automated test runner** for easy execution
- ✅ **Detailed documentation** for understanding results
- ✅ **Baseline vs gateway comparison** to quantify E2SAR overhead

The test is **ready to run** and will help you understand the performance characteristics of the iceoryx-E2SAR integration.
