/**
 * @file baseline_receiver.cpp
 * @brief Baseline performance test receiver (separate process)
 */

#include <iceoryx_posh/popo/untyped_subscriber.hpp>
#include <iceoryx_posh/runtime/posh_runtime.hpp>
#include <iostream>
#include <fstream>
#include <chrono>
#include <vector>
#include <algorithm>
#include <numeric>
#include <string>
#include <thread>

using namespace std::chrono;

struct TimestampedPayload {
    uint64_t timestamp_ns;
    uint64_t sequence;
    uint8_t data[0];
};

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cerr << "Usage: " << argv[0] << " <num_messages> <message_size> <output_file>\n";
        return 1;
    }

    size_t numMessages = std::stoul(argv[1]);
    size_t messageSize = std::stoul(argv[2]);
    std::string outputFile = argv[3];

    // Initialize iceoryx runtime
    iox::runtime::PoshRuntime::initRuntime(
        iox::RuntimeName_t(iox::cxx::TruncateToCapacity, "BaselineReceiver")
    );

    // Create subscriber
    iox::popo::UntypedSubscriber subscriber(
        iox::capro::ServiceDescription{"Perf", "Baseline", "Data"}
    );
    subscriber.subscribe();

    // Give time for subscription to be established
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    std::cout << "[Receiver] Subscribed and ready, waiting for " << numMessages << " messages...\n";

    // Collect latencies
    std::vector<double> latenciesUs;
    latenciesUs.reserve(numMessages);
    size_t received = 0;
    auto startTime = steady_clock::now();

    // Wait for messages with timeout
    auto lastReceiveTime = steady_clock::now();
    const auto timeout = seconds(30);  // Increased timeout

    while (received < numMessages) {
        if (subscriber.hasData()) {
            subscriber.take()
                .and_then([&](const void* userPayload) {
                    const auto* payload = static_cast<const TimestampedPayload*>(userPayload);
                    auto now = steady_clock::now().time_since_epoch().count();
                    double latency = (now - payload->timestamp_ns) / 1000.0;
                    latenciesUs.push_back(latency);
                    received++;
                    lastReceiveTime = steady_clock::now();
                });
        } else {
            std::this_thread::sleep_for(std::chrono::microseconds(10));

            // Check timeout
            if (steady_clock::now() - lastReceiveTime > timeout) {
                std::cerr << "[Receiver] Timeout waiting for messages (got " << received << "/" << numMessages << ")\n";
                break;
            }
        }
    }

    auto endTime = steady_clock::now();
    double durationSeconds = duration_cast<duration<double>>(endTime - startTime).count();

    std::cout << "[Receiver] Received " << received << " messages in " << durationSeconds << " seconds\n";

    // Calculate statistics
    double avgLatency = 0;
    double minLatency = 0;
    double maxLatency = 0;
    double p95Latency = 0;
    double p99Latency = 0;

    if (!latenciesUs.empty()) {
        avgLatency = std::accumulate(latenciesUs.begin(), latenciesUs.end(), 0.0) / latenciesUs.size();
        auto sorted = latenciesUs;
        std::sort(sorted.begin(), sorted.end());
        minLatency = sorted.front();
        maxLatency = sorted.back();
        p95Latency = sorted[static_cast<size_t>(sorted.size() * 0.95)];
        p99Latency = sorted[static_cast<size_t>(sorted.size() * 0.99)];
    }

    // Write results to file
    std::ofstream out(outputFile);
    out << "received=" << received << "\n";
    out << "duration=" << durationSeconds << "\n";
    out << "min_latency=" << minLatency << "\n";
    out << "avg_latency=" << avgLatency << "\n";
    out << "p95_latency=" << p95Latency << "\n";
    out << "p99_latency=" << p99Latency << "\n";
    out << "max_latency=" << maxLatency << "\n";
    out.close();

    std::cout << "[Receiver] Results written to " << outputFile << "\n";

    return 0;
}
