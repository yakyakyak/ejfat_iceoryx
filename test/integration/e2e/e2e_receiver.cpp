/**
 * @file e2e_receiver.cpp
 * @brief Standalone receiver process for E2E integrity tests
 */

#include "e2e_common.hpp"
#include <iceoryx_posh/popo/untyped_subscriber.hpp>
#include <iceoryx_posh/runtime/posh_runtime.hpp>
#include <iostream>
#include <chrono>
#include <thread>

using namespace std::chrono;

int main(int argc, char** argv) {
    if (argc < 2 || argc > 3) {
        std::cerr << "Usage: " << argv[0] << " <test_dir> [sink_id]\n";
        return 1;
    }

    std::string testDir = argv[1];
    std::string sinkId = (argc >= 3) ? argv[2] : "Sink";
    std::string paramsFile = testDir + "/params.txt";
    std::string gatewayReadyFile = testDir + "/gateway_ready";
    std::string receiverReadyFile = testDir + "/receiver_" + sinkId + "_ready";
    std::string resultsFile = testDir + "/receiver_" + sinkId + "_results.txt";

    // Read test parameters
    e2e::TestParams params;
    if (!e2e::readParams(paramsFile, params)) {
        std::cerr << "[Receiver] Failed to read params from " << paramsFile << "\n";
        return 1;
    }

    std::cout << "[Receiver] Test: " << params.testName
              << ", Size: " << params.messageSize
              << ", Count: " << params.messageCount << "\n";

    // Initialize iceoryx runtime
    std::string runtimeName = "E2E_Receiver_" + sinkId;
    iox::runtime::PoshRuntime::initRuntime(
        iox::RuntimeName_t(iox::cxx::TruncateToCapacity, runtimeName.c_str())
    );

    // Wait for gateway to be ready
    std::cout << "[Receiver] Waiting for gateway...\n";
    if (!e2e::waitForFile(gatewayReadyFile, 30)) {
        std::cerr << "[Receiver] Timeout waiting for gateway\n";
        return 1;
    }

    // Create subscriber
    iox::popo::UntypedSubscriber subscriber(
        iox::capro::ServiceDescription{"E2E", sinkId.c_str(), "Data"}
    );
    subscriber.subscribe();

    // Give time for subscription to be established
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Signal ready
    std::cout << "[Receiver] Subscribed, signaling ready...\n";
    if (!e2e::touchFile(receiverReadyFile)) {
        std::cerr << "[Receiver] Failed to create ready file\n";
        return 1;
    }

    e2e::ReceiverResults results;
    results.messagesReceived = 0;
    results.messagesVerified = 0;
    results.messagesFailed = 0;
    results.totalBytes = 0;

    size_t expectedSequence = 0;
    auto startTime = steady_clock::now();
    auto lastReceiveTime = steady_clock::now();
    const auto timeout = seconds(30);

    std::cout << "[Receiver] Waiting for messages...\n";

    // Receive and verify messages
    while (expectedSequence < params.messageCount) {
        if (subscriber.hasData()) {
            subscriber.take()
                .and_then([&](const void* userPayload) {
                    results.messagesReceived++;
                    results.totalBytes += params.messageSize;

                    // Verify payload
                    auto verifyResult = e2e::verifyPayload(
                        userPayload,
                        params.messageSize,
                        expectedSequence
                    );

                    if (verifyResult.success) {
                        results.messagesVerified++;
                    } else {
                        results.messagesFailed++;
                        results.failedSequences.push_back(expectedSequence);

                        // Record first error
                        if (results.firstError.empty()) {
                            results.firstError = verifyResult.errorMessage +
                                " (seq=" + std::to_string(expectedSequence) +
                                ", offset=" + std::to_string(verifyResult.firstErrorOffset) +
                                ", expected=0x" + std::to_string(verifyResult.expectedValue) +
                                ", actual=0x" + std::to_string(verifyResult.actualValue) + ")";

                            std::cerr << "[Receiver] VERIFY FAILED: " << results.firstError << "\n";
                        }
                    }

                    expectedSequence++;
                    lastReceiveTime = steady_clock::now();
                })
                .or_else([](auto& error) {
                    // No data available
                });
        } else {
            // No data, check timeout
            std::this_thread::sleep_for(std::chrono::milliseconds(10));

            if (steady_clock::now() - lastReceiveTime > timeout) {
                std::cerr << "[Receiver] Timeout waiting for messages (got "
                         << results.messagesReceived << "/" << params.messageCount << ")\n";
                break;
            }
        }
    }

    auto endTime = steady_clock::now();
    results.durationSeconds = duration_cast<duration<double>>(endTime - startTime).count();

    std::cout << "[Receiver] Received " << results.messagesReceived
              << ", Verified " << results.messagesVerified
              << ", Failed " << results.messagesFailed
              << " (" << results.totalBytes << " bytes) in "
              << results.durationSeconds << " seconds\n";

    // Write results
    if (!e2e::writeReceiverResults(results, resultsFile)) {
        std::cerr << "[Receiver] Failed to write results\n";
        return 1;
    }

    std::cout << "[Receiver] Results written to " << resultsFile << "\n";

    return 0;
}
