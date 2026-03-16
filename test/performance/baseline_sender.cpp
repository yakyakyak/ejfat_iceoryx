/**
 * @file baseline_sender.cpp
 * @brief Baseline performance test sender (separate process)
 */

#include <iceoryx_posh/popo/untyped_publisher.hpp>
#include <iceoryx_posh/runtime/posh_runtime.hpp>
#include <iostream>
#include <fstream>
#include <chrono>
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
        iox::RuntimeName_t(iox::cxx::TruncateToCapacity, "BaselineSender")
    );

    // Create publisher
    iox::popo::UntypedPublisher publisher(
        iox::capro::ServiceDescription{"Perf", "Baseline", "Data"}
    );
    publisher.offer();

    std::cout << "[Sender] Waiting for subscriber to connect...\n";

    // Wait for at least one subscriber
    while (!publisher.hasSubscribers()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    // Give extra time for subscriber to fully initialize
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    std::cout << "[Sender] Subscriber detected, starting send...\n";

    std::cout << "[Sender] Sending " << numMessages << " messages of " << messageSize << " bytes...\n";

    size_t sent = 0;
    uint64_t totalBytes = 0;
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
                sent++;
                totalBytes += messageSize;
            })
            .or_else([](auto& error) {
                std::cerr << "[Sender] Failed to loan memory\n";
            });

        // Small delay to prevent overwhelming receiver (still very fast)
        if (i % 100 == 99) {
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
    }

    auto endTime = steady_clock::now();
    double durationSeconds = duration_cast<duration<double>>(endTime - startTime).count();

    std::cout << "[Sender] Sent " << sent << " messages in " << durationSeconds << " seconds\n";

    // Write results to file
    std::ofstream out(outputFile);
    out << "sent=" << sent << "\n";
    out << "bytes=" << totalBytes << "\n";
    out << "duration=" << durationSeconds << "\n";
    out.close();

    std::cout << "[Sender] Results written to " << outputFile << "\n";

    // Give receiver time to finish
    std::this_thread::sleep_for(std::chrono::milliseconds(500));

    return 0;
}
