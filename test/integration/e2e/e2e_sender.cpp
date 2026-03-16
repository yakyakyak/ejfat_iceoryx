/**
 * @file e2e_sender.cpp
 * @brief Standalone sender process for E2E integrity tests
 */

#include "e2e_common.hpp"
#include <iceoryx_posh/popo/untyped_publisher.hpp>
#include <iceoryx_posh/runtime/posh_runtime.hpp>
#include <iostream>
#include <chrono>
#include <thread>
#include <vector>
#include <sys/stat.h>
#include <cstring>

using namespace std::chrono;

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "Usage: " << argv[0] << " <test_dir>\n";
        return 1;
    }

    std::string testDir = argv[1];
    std::string paramsFile = testDir + "/params.txt";
    std::string gatewayReadyFile = testDir + "/gateway_ready";
    std::string receiverReadyFile = testDir + "/receiver_ready";
    std::string resultsFile = testDir + "/sender_results.txt";

    // Read test parameters
    e2e::TestParams params;
    if (!e2e::readParams(paramsFile, params)) {
        std::cerr << "[Sender] Failed to read params from " << paramsFile << "\n";
        return 1;
    }

    std::cout << "[Sender] Test: " << params.testName
              << ", Size: " << params.messageSize
              << ", Count: " << params.messageCount << "\n";

    // Initialize iceoryx runtime
    iox::runtime::PoshRuntime::initRuntime(
        iox::RuntimeName_t(iox::cxx::TruncateToCapacity, "E2E_Sender")
    );

    // Wait for gateway to be ready
    std::cout << "[Sender] Waiting for gateway...\n";
    if (!e2e::waitForFile(gatewayReadyFile, 30)) {
        std::cerr << "[Sender] Timeout waiting for gateway\n";
        return 1;
    }

    // Wait for all receivers to be ready
    std::cout << "[Sender] Waiting for " << params.receiverCount << " receiver(s)...\n";
    for (size_t i = 1; i <= params.receiverCount; i++) {
        std::string sinkId = (params.receiverCount == 1) ? "Sink" : ("Sink" + std::to_string(i));
        std::string receiverFile = testDir + "/receiver_" + sinkId + "_ready";
        std::cout << "[Sender] Waiting for " << sinkId << "...\n";
        if (!e2e::waitForFile(receiverFile, 30)) {
            std::cerr << "[Sender] Timeout waiting for receiver " << sinkId << "\n";
            return 1;
        }
    }

    // Create publisher
    iox::popo::UntypedPublisher publisher(
        iox::capro::ServiceDescription{"E2E", "Source", "Data"}
    );
    publisher.offer();

    // Wait for subscriber to connect
    std::cout << "[Sender] Waiting for subscriber...\n";
    while (!publisher.hasSubscribers()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    // Give extra time for full subscription establishment
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    std::cout << "[Sender] Subscriber connected, starting send...\n";

    // Allocate pattern buffer
    std::vector<uint8_t> patternBuffer(params.messageSize);

    e2e::SenderResults results;
    results.messagesSent = 0;
    results.totalBytes = 0;

    auto startTime = steady_clock::now();

    // Send messages
    for (size_t i = 0; i < params.messageCount; i++) {
        // Generate pattern
        e2e::fillPattern(patternBuffer.data(), params.messageSize, i, params.pattern);

        // Publish via iceoryx
        publisher.loan(params.messageSize)
            .and_then([&](void* userPayload) {
                std::memcpy(userPayload, patternBuffer.data(), params.messageSize);
                publisher.publish(userPayload);
                results.messagesSent++;
                results.totalBytes += params.messageSize;
            })
            .or_else([](auto& error) {
                std::cerr << "[Sender] Failed to loan memory\n";
            });

        // Small delay between messages to avoid overwhelming
        if (params.messageCount > 10 && i % 10 == 9) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    auto endTime = steady_clock::now();
    results.durationSeconds = duration_cast<duration<double>>(endTime - startTime).count();

    std::cout << "[Sender] Sent " << results.messagesSent
              << " messages (" << results.totalBytes << " bytes) in "
              << results.durationSeconds << " seconds\n";

    // Write results
    if (!e2e::writeSenderResults(results, resultsFile)) {
        std::cerr << "[Sender] Failed to write results\n";
        return 1;
    }

    std::cout << "[Sender] Results written to " << resultsFile << "\n";

    // Give receiver time to finish
    std::this_thread::sleep_for(std::chrono::milliseconds(500));

    return 0;
}
