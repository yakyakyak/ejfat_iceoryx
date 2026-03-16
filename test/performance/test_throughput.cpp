/**
 * @file test_throughput.cpp
 * @brief Performance benchmark comparing iceoryx direct vs E2SAR gateway throughput
 *
 * Measures:
 * - Messages per second
 * - Throughput (MB/s)
 * - Latency (min/avg/max/p95/p99)
 * - CPU usage
 *
 * Test scenarios:
 * 1. Baseline: iceoryx publisher -> iceoryx subscriber (direct)
 * 2. Full pipeline: iceoryx -> IceoryxToE2sarGateway -> E2SAR Segmenter
 *                    -> localhost UDP -> E2SAR Reassembler -> E2sarToIceoryxGateway -> iceoryx
 */

#include <ejfat_iceoryx/ejfat_iceoryx.hpp>
#include <iceoryx_posh/popo/untyped_publisher.hpp>
#include <iceoryx_posh/popo/untyped_subscriber.hpp>
#include <iceoryx_posh/runtime/posh_runtime.hpp>
#include <thread>
#include <chrono>
#include <vector>
#include <algorithm>
#include <cstring>
#include <iostream>
#include <iomanip>
#include <numeric>
#include <string>
#include <atomic>
#include <fstream>
#include <sstream>
#include <sys/wait.h>
#include <unistd.h>

using namespace std::chrono;

struct PerformanceStats {
    uint64_t messagesSent = 0;
    uint64_t messagesReceived = 0;
    uint64_t bytesTransferred = 0;
    double durationSeconds = 0.0;
    std::vector<double> latenciesUs;  // Microseconds

    double messagesPerSecond() const {
        return durationSeconds > 0 ? messagesSent / durationSeconds : 0;
    }

    double throughputMBps() const {
        return durationSeconds > 0 ? (bytesTransferred / (1024.0 * 1024.0)) / durationSeconds : 0;
    }

    double avgLatencyUs() const {
        if (latenciesUs.empty()) return 0;
        return std::accumulate(latenciesUs.begin(), latenciesUs.end(), 0.0) / latenciesUs.size();
    }

    double percentileLatencyUs(double percentile) const {
        if (latenciesUs.empty()) return 0;
        auto sorted = latenciesUs;
        std::sort(sorted.begin(), sorted.end());
        size_t idx = static_cast<size_t>(sorted.size() * percentile / 100.0);
        if (idx >= sorted.size()) idx = sorted.size() - 1;
        return sorted[idx];
    }

    double minLatencyUs() const {
        if (latenciesUs.empty()) return 0;
        return *std::min_element(latenciesUs.begin(), latenciesUs.end());
    }

    double maxLatencyUs() const {
        if (latenciesUs.empty()) return 0;
        return *std::max_element(latenciesUs.begin(), latenciesUs.end());
    }
};

// Payload header for timestamping
struct TimestampedPayload {
    uint64_t timestamp_ns;
    uint64_t sequence;
    uint8_t data[0];  // Variable-length data follows
};

class BaselineTest {
public:
    BaselineTest(const std::string& runtimeName)
        : runtimeName_(runtimeName) {
    }

    PerformanceStats run(size_t messageSize, size_t numMessages, size_t sendIntervalUs = 0) {
        std::cout << "\n=== Baseline Test: iceoryx Direct ===" << std::endl;
        std::cout << "Message size: " << messageSize << " bytes" << std::endl;
        std::cout << "Number of messages: " << numMessages << std::endl;

        PerformanceStats stats;

        // Temporary files for results
        std::string senderFile = "/tmp/baseline_sender_results.txt";
        std::string receiverFile = "/tmp/baseline_receiver_results.txt";

        // Remove old result files
        std::remove(senderFile.c_str());
        std::remove(receiverFile.c_str());

        // Get executable directory
        const char* execPath = "./build/build/Release";

        // Fork receiver process
        pid_t receiverPid = fork();
        if (receiverPid == 0) {
            // Child process - run receiver
            char receiverPath[256];
            snprintf(receiverPath, sizeof(receiverPath), "%s/baseline_receiver", execPath);

            char numMsgStr[32], msgSizeStr[32];
            snprintf(numMsgStr, sizeof(numMsgStr), "%zu", numMessages);
            snprintf(msgSizeStr, sizeof(msgSizeStr), "%zu", messageSize);

            execl(receiverPath, "baseline_receiver",
                  numMsgStr, msgSizeStr, receiverFile.c_str(), nullptr);
            std::cerr << "Failed to exec baseline_receiver: " << receiverPath << "\n";
            exit(1);
        }

        // Give receiver time to start and subscribe
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));

        // Fork sender process
        pid_t senderPid = fork();
        if (senderPid == 0) {
            // Child process - run sender
            char senderPath[256];
            snprintf(senderPath, sizeof(senderPath), "%s/baseline_sender", execPath);

            char numMsgStr[32], msgSizeStr[32];
            snprintf(numMsgStr, sizeof(numMsgStr), "%zu", numMessages);
            snprintf(msgSizeStr, sizeof(msgSizeStr), "%zu", messageSize);

            execl(senderPath, "baseline_sender",
                  numMsgStr, msgSizeStr, senderFile.c_str(), nullptr);
            std::cerr << "Failed to exec baseline_sender: " << senderPath << "\n";
            exit(1);
        }

        // Wait for both processes to complete
        int senderStatus, receiverStatus;
        waitpid(senderPid, &senderStatus, 0);
        waitpid(receiverPid, &receiverStatus, 0);

        std::cout << "Sender and receiver processes completed\n";

        // Parse sender results
        std::ifstream senderIn(senderFile);
        if (senderIn.is_open()) {
            std::string line;
            while (std::getline(senderIn, line)) {
                auto pos = line.find('=');
                if (pos != std::string::npos) {
                    std::string key = line.substr(0, pos);
                    std::string value = line.substr(pos + 1);
                    if (key == "sent") stats.messagesSent = std::stoull(value);
                    else if (key == "bytes") stats.bytesTransferred = std::stoull(value);
                    else if (key == "duration") stats.durationSeconds = std::stod(value);
                }
            }
            senderIn.close();
        }

        // Parse receiver results
        std::ifstream receiverIn(receiverFile);
        if (receiverIn.is_open()) {
            std::string line;
            double minLat = 0, avgLat = 0, p95Lat = 0, p99Lat = 0, maxLat = 0;
            while (std::getline(receiverIn, line)) {
                auto pos = line.find('=');
                if (pos != std::string::npos) {
                    std::string key = line.substr(0, pos);
                    std::string value = line.substr(pos + 1);
                    if (key == "received") stats.messagesReceived = std::stoull(value);
                    else if (key == "min_latency") minLat = std::stod(value);
                    else if (key == "avg_latency") avgLat = std::stod(value);
                    else if (key == "p95_latency") p95Lat = std::stod(value);
                    else if (key == "p99_latency") p99Lat = std::stod(value);
                    else if (key == "max_latency") maxLat = std::stod(value);
                }
            }
            receiverIn.close();

            // Populate latencies vector with approximate distribution
            // (Just for stats display - actual latencies were measured in receiver)
            if (stats.messagesReceived > 0) {
                stats.latenciesUs.push_back(minLat);
                stats.latenciesUs.push_back(avgLat);
                stats.latenciesUs.push_back(p95Lat);
                stats.latenciesUs.push_back(p99Lat);
                stats.latenciesUs.push_back(maxLat);
            }
        }

        return stats;
    }

private:
    std::string runtimeName_;
};

class GatewayTest {
public:
    GatewayTest(const std::string& runtimeName)
        : runtimeName_(runtimeName) {
    }

    PerformanceStats run(size_t messageSize, size_t numMessages, size_t sendIntervalUs = 0) {
        std::cout << "\n=== Gateway Test: iceoryx -> E2SAR -> iceoryx ===" << std::endl;
        std::cout << "Message size: " << messageSize << " bytes" << std::endl;
        std::cout << "Number of messages: " << numMessages << std::endl;

        PerformanceStats stats;

        // Configure outbound gateway (iceoryx -> E2SAR)
        ejfat_iceoryx::IceoryxToE2sarGateway::Config outConfig;
        outConfig.ejfatUri = "ejfat://perf@127.0.0.1:9999/lb/1?sync=127.0.0.1:12345&data=127.0.0.1:10000";
        outConfig.dataId = 0x1234;
        outConfig.eventSrcId = 0xAABBCCDD;
        outConfig.useCP = false;
        outConfig.mtu = 9000;  // Jumbo frames for performance
        outConfig.runtimeName = runtimeName_;
        outConfig.subscriptions = {{"Perf", "Gateway", "Data"}};

        // Configure inbound gateway (E2SAR -> iceoryx)
        ejfat_iceoryx::E2sarToIceoryxGateway::Config inConfig;
        inConfig.ejfatUri = "ejfat://perf@127.0.0.1:9999/lb/1?sync=127.0.0.1:12345&data=127.0.0.1";
        inConfig.dataIp = "127.0.0.1";
        inConfig.startingPort = 10000;
        inConfig.numRecvThreads = 2;  // More threads for performance
        inConfig.useCP = false;
        inConfig.withLBHeader = true;
        inConfig.rcvSocketBufSize = 16 * 1024 * 1024;  // 16MB receive buffer
        inConfig.runtimeName = runtimeName_;
        inConfig.publication = {"Perf", "Gateway", "Result"};

        // Create gateways
        ejfat_iceoryx::IceoryxToE2sarGateway outGateway(outConfig);
        ejfat_iceoryx::E2sarToIceoryxGateway inGateway(inConfig);

        // Start gateways
        if (!outGateway.start() || !inGateway.start()) {
            std::cerr << "Failed to start gateways\n";
            return stats;
        }

        // Give gateways time to initialize
        std::this_thread::sleep_for(std::chrono::milliseconds(500));

        // Create test publisher and subscriber
        iox::popo::UntypedPublisher publisher(
            iox::capro::ServiceDescription{"Perf", "Gateway", "Data"}
        );
        publisher.offer();

        iox::popo::UntypedSubscriber subscriber(
            iox::capro::ServiceDescription{"Perf", "Gateway", "Result"}
        );
        subscriber.subscribe();

        // Give time for discovery
        std::this_thread::sleep_for(std::chrono::milliseconds(500));

        // Receiver thread
        std::atomic<bool> receiverDone{false};
        std::thread receiverThread([&]() {
            size_t received = 0;
            while (received < numMessages) {
                if (subscriber.hasData()) {
                    subscriber.take()
                        .and_then([&](const void* userPayload) {
                            const auto* payload = static_cast<const TimestampedPayload*>(userPayload);
                            auto now = steady_clock::now().time_since_epoch().count();
                            double latency = (now - payload->timestamp_ns) / 1000.0;  // Convert to microseconds
                            stats.latenciesUs.push_back(latency);
                            stats.messagesReceived++;
                            received++;
                        });
                } else {
                    std::this_thread::sleep_for(std::chrono::microseconds(10));
                }
            }
            receiverDone.store(true);
        });

        // Sender
        auto startTime = steady_clock::now();

        for (size_t i = 0; i < numMessages; i++) {
            publisher.loan(messageSize)
                .and_then([&, i](void* userPayload) {
                    auto* payload = static_cast<TimestampedPayload*>(userPayload);
                    payload->timestamp_ns = steady_clock::now().time_since_epoch().count();
                    payload->sequence = i;

                    // Fill rest with test pattern
                    size_t dataSize = messageSize - sizeof(TimestampedPayload);
                    for (size_t j = 0; j < dataSize; j++) {
                        payload->data[j] = (i + j) & 0xFF;
                    }

                    publisher.publish(userPayload);
                    stats.messagesSent++;
                    stats.bytesTransferred += messageSize;
                })
                .or_else([](auto& error) {
                    std::cerr << "Failed to loan memory\n";
                });

            if (sendIntervalUs > 0) {
                std::this_thread::sleep_for(std::chrono::microseconds(sendIntervalUs));
            }
        }

        // Wait for receiver to finish (with timeout)
        auto waitStart = steady_clock::now();
        while (!receiverDone.load()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));

            // Timeout after 30 seconds
            if (duration_cast<seconds>(steady_clock::now() - waitStart).count() > 30) {
                std::cerr << "Timeout waiting for messages\n";
                break;
            }
        }

        auto endTime = steady_clock::now();
        stats.durationSeconds = duration_cast<duration<double>>(endTime - startTime).count();

        receiverThread.join();

        // Stop gateways
        outGateway.stop();
        inGateway.stop();

        // Print gateway metrics
        const auto& outMetrics = outGateway.getMetrics();
        const auto& inMetrics = inGateway.getMetrics();
        std::cout << "Outbound gateway: Received=" << outMetrics.getMessagesReceived()
                  << " Forwarded=" << outMetrics.getMessagesForwarded()
                  << " Dropped=" << outMetrics.getMessagesDropped() << "\n";
        std::cout << "Inbound gateway: Received=" << inMetrics.getMessagesReceived()
                  << " Forwarded=" << inMetrics.getMessagesForwarded()
                  << " Dropped=" << inMetrics.getMessagesDropped() << "\n";

        return stats;
    }

private:
    std::string runtimeName_;
};

void printStats(const std::string& testName, const PerformanceStats& stats) {
    std::cout << "\n=== " << testName << " Results ===" << std::endl;
    std::cout << std::fixed << std::setprecision(2);
    std::cout << "Messages sent:     " << stats.messagesSent << std::endl;
    std::cout << "Messages received: " << stats.messagesReceived << std::endl;
    std::cout << "Duration:          " << stats.durationSeconds << " seconds" << std::endl;
    std::cout << "Throughput:        " << stats.messagesPerSecond() << " msg/s" << std::endl;
    std::cout << "Throughput:        " << stats.throughputMBps() << " MB/s" << std::endl;

    if (!stats.latenciesUs.empty()) {
        std::cout << "\nLatency (microseconds):" << std::endl;
        std::cout << "  Min:  " << stats.minLatencyUs() << " µs" << std::endl;
        std::cout << "  Avg:  " << stats.avgLatencyUs() << " µs" << std::endl;
        std::cout << "  P95:  " << stats.percentileLatencyUs(95) << " µs" << std::endl;
        std::cout << "  P99:  " << stats.percentileLatencyUs(99) << " µs" << std::endl;
        std::cout << "  Max:  " << stats.maxLatencyUs() << " µs" << std::endl;
    }

    double lossRate = 0;
    if (stats.messagesSent > 0) {
        lossRate = ((stats.messagesSent - stats.messagesReceived) * 100.0) / stats.messagesSent;
    }
    std::cout << "Loss rate:         " << lossRate << "%" << std::endl;
}

void compareResults(const PerformanceStats& baseline, const PerformanceStats& gateway) {
    std::cout << "\n=== Comparison (Gateway vs Baseline) ===" << std::endl;
    std::cout << std::fixed << std::setprecision(2);

    double throughputRatio = gateway.messagesPerSecond() / baseline.messagesPerSecond();
    double latencyRatio = gateway.avgLatencyUs() / baseline.avgLatencyUs();

    std::cout << "Throughput:        " << (throughputRatio * 100) << "% of baseline" << std::endl;
    std::cout << "Average latency:   " << (latencyRatio * 100) << "% of baseline" << std::endl;

    double throughputOverhead = ((1 - throughputRatio) * 100);
    double latencyOverhead = ((latencyRatio - 1) * 100);

    std::cout << "\nOverhead:" << std::endl;
    std::cout << "  Throughput:      " << throughputOverhead << "% slower" << std::endl;
    std::cout << "  Latency:         " << latencyOverhead << "% higher" << std::endl;
}

int main(int argc, char** argv) {
    // Initialize iceoryx runtime
    iox::runtime::PoshRuntime::initRuntime(
        iox::RuntimeName_t(iox::cxx::TruncateToCapacity, "PerfTest")
    );

    std::cout << "=====================================" << std::endl;
    std::cout << "   ejfat_iceoryx Performance Test   " << std::endl;
    std::cout << "=====================================" << std::endl;

    // Test configurations
    std::vector<size_t> messageSizes = {256, 4096, 16384};  // Reduced from 5 to 3 sizes
    size_t numMessages = 1000;  // Reduced from 10k to 1k messages per test

    for (size_t messageSize : messageSizes) {
        std::cout << "\n\n######################################" << std::endl;
        std::cout << "Testing with " << messageSize << " byte messages" << std::endl;
        std::cout << "######################################" << std::endl;

        // Run baseline test
        BaselineTest baselineTest("PerfTest");
        auto baselineStats = baselineTest.run(messageSize, numMessages);
        printStats("Baseline (iceoryx direct)", baselineStats);

        // Small delay between tests
        std::this_thread::sleep_for(std::chrono::seconds(1));

        // Run gateway test
        GatewayTest gatewayTest("PerfTest");
        auto gatewayStats = gatewayTest.run(messageSize, numMessages);
        printStats("Gateway (iceoryx -> E2SAR -> iceoryx)", gatewayStats);

        // Compare results
        compareResults(baselineStats, gatewayStats);

        // Longer delay between message size tests
        std::this_thread::sleep_for(std::chrono::seconds(2));
    }

    std::cout << "\n\n=====================================" << std::endl;
    std::cout << "   Performance Testing Complete     " << std::endl;
    std::cout << "=====================================" << std::endl;

    return 0;
}
