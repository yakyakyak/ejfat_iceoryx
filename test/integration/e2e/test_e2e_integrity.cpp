/**
 * @file test_e2e_integrity.cpp
 * @brief GoogleTest driver for end-to-end data integrity tests
 */

#include "e2e_common.hpp"
#include <ejfat_iceoryx/ejfat_iceoryx.hpp>
#include <iceoryx_posh/runtime/posh_runtime.hpp>
#include <gtest/gtest.h>
#include <thread>
#include <chrono>
#include <sys/wait.h>
#include <unistd.h>
#include <cstdlib>
#include <filesystem>

namespace fs = std::filesystem;

class E2EIntegrityTest : public ::testing::Test {
protected:
    std::string testDir;
    std::unique_ptr<ejfat_iceoryx::IceoryxToE2sarGateway> outGateway;
    std::unique_ptr<ejfat_iceoryx::E2sarToIceoryxGateway> inGateway;

    void SetUp() override {
        // Initialize iceoryx runtime
        iox::runtime::PoshRuntime::initRuntime(
            iox::RuntimeName_t(iox::cxx::TruncateToCapacity, "E2E_TestDriver")
        );

        // Create test directory
        testDir = "/tmp/e2e_test";
        fs::remove_all(testDir);
        fs::create_directories(testDir);
    }

    void TearDown() override {
        // Stop gateways if running
        if (outGateway) outGateway->stop();
        if (inGateway) inGateway->stop();

        // Clean up test directory
        fs::remove_all(testDir);
    }

    /**
     * Setup and start gateways
     */
    bool setupGateways() {
        // Configure outbound gateway (iceoryx -> E2SAR)
        ejfat_iceoryx::IceoryxToE2sarGateway::Config outConfig;
        outConfig.ejfatUri = "ejfat://e2e@127.0.0.1:9999/lb/1?sync=127.0.0.1:12345&data=127.0.0.1:10000";
        outConfig.dataId = 0xE2E2;
        outConfig.useCP = false;
        outConfig.mtu = 1500;
        outConfig.runtimeName = "E2E_TestDriver";
        outConfig.subscriptions = {{"E2E", "Source", "Data"}};

        // Configure inbound gateway (E2SAR -> iceoryx)
        ejfat_iceoryx::E2sarToIceoryxGateway::Config inConfig;
        inConfig.ejfatUri = "ejfat://e2e@127.0.0.1:9999/lb/1?sync=127.0.0.1:12345&data=127.0.0.1";
        inConfig.withLBHeader = true;  // CRITICAL for back-to-back
        inConfig.dataIp = "127.0.0.1";
        inConfig.startingPort = 10000;
        inConfig.numRecvThreads = 1;
        inConfig.useCP = false;
        inConfig.runtimeName = "E2E_TestDriver";
        inConfig.publication = {"E2E", "Sink", "Data"};

        // Create and start gateways
        outGateway = std::make_unique<ejfat_iceoryx::IceoryxToE2sarGateway>(outConfig);
        inGateway = std::make_unique<ejfat_iceoryx::E2sarToIceoryxGateway>(inConfig);

        std::cout << "[Gateway] Starting outbound gateway...\n";
        if (!outGateway->start()) {
            std::cerr << "[Gateway] Failed to start outbound gateway\n";
            return false;
        }

        std::cout << "[Gateway] Starting inbound gateway...\n";
        if (!inGateway->start()) {
            std::cerr << "[Gateway] Failed to start inbound gateway\n";
            return false;
        }

        // Give gateways time to initialize
        std::this_thread::sleep_for(std::chrono::milliseconds(500));

        // Signal gateway ready
        e2e::touchFile(testDir + "/gateway_ready");

        std::cout << "[Gateway] Both gateways started successfully\n";
        return true;
    }

    /**
     * Run a complete E2E test
     */
    void runE2ETest(const std::string& testName,
                    size_t messageSize,
                    size_t messageCount,
                    e2e::PatternType pattern) {

        std::cout << "\n=== E2E Test: " << testName << " ===\n";

        // Write test parameters
        e2e::TestParams params;
        params.testName = testName;
        params.messageSize = messageSize;
        params.messageCount = messageCount;
        params.pattern = pattern;

        ASSERT_TRUE(e2e::writeParams(params, testDir + "/params.txt"))
            << "Failed to write test parameters";

        // Setup gateways
        ASSERT_TRUE(setupGateways()) << "Failed to setup gateways";

        // Get executable paths (build directory)
        std::string buildDir = CMAKE_BINARY_DIR;
        std::string senderExe = buildDir + "/e2e_sender";
        std::string receiverExe = buildDir + "/e2e_receiver";

        // Fork receiver process
        pid_t receiverPid = fork();
        ASSERT_NE(receiverPid, -1) << "Failed to fork receiver";

        if (receiverPid == 0) {
            // Child process: run receiver
            execl(receiverExe.c_str(), "e2e_receiver", testDir.c_str(), nullptr);
            std::cerr << "[Test] Failed to exec receiver: " << receiverExe << "\n";
            exit(1);
        }

        // Wait for receiver to be ready
        ASSERT_TRUE(e2e::waitForFile(testDir + "/receiver_ready", 30))
            << "Receiver did not signal ready";
        std::cout << "[Sync] Receiver ready\n";

        // Fork sender process
        pid_t senderPid = fork();
        ASSERT_NE(senderPid, -1) << "Failed to fork sender";

        if (senderPid == 0) {
            // Child process: run sender
            execl(senderExe.c_str(), "e2e_sender", testDir.c_str(), nullptr);
            std::cerr << "[Test] Failed to exec sender: " << senderExe << "\n";
            exit(1);
        }

        std::cout << "[Sync] Sender started\n";

        // Wait for both processes to complete
        int senderStatus, receiverStatus;
        ASSERT_EQ(waitpid(senderPid, &senderStatus, 0), senderPid)
            << "Failed to wait for sender";
        ASSERT_EQ(waitpid(receiverPid, &receiverStatus, 0), receiverPid)
            << "Failed to wait for receiver";

        ASSERT_TRUE(WIFEXITED(senderStatus) && WEXITSTATUS(senderStatus) == 0)
            << "Sender process failed";
        ASSERT_TRUE(WIFEXITED(receiverStatus) && WEXITSTATUS(receiverStatus) == 0)
            << "Receiver process failed";

        // Read results
        e2e::SenderResults senderResults;
        e2e::ReceiverResults receiverResults;

        ASSERT_TRUE(e2e::readSenderResults(testDir + "/sender_results.txt", senderResults))
            << "Failed to read sender results";
        ASSERT_TRUE(e2e::readReceiverResults(testDir + "/receiver_results.txt", receiverResults))
            << "Failed to read receiver results";

        // Get gateway metrics
        const auto& outMetrics = outGateway->getMetrics();
        const auto& inMetrics = inGateway->getMetrics();

        // Print summary
        std::cout << "[Results] Sent: " << senderResults.messagesSent
                  << ", Received: " << receiverResults.messagesReceived
                  << ", Verified: " << receiverResults.messagesVerified
                  << ", Failed: " << receiverResults.messagesFailed << "\n";
        std::cout << "[Metrics] Outbound forwarded: " << outMetrics.getMessagesForwarded()
                  << ", Inbound forwarded: " << inMetrics.getMessagesForwarded() << "\n";

        // Verify results
        EXPECT_EQ(senderResults.messagesSent, messageCount)
            << "Sender did not send all messages";
        EXPECT_EQ(receiverResults.messagesReceived, messageCount)
            << "Receiver did not receive all messages";
        EXPECT_EQ(receiverResults.messagesVerified, messageCount)
            << "Not all messages verified. First error: " << receiverResults.firstError;
        EXPECT_EQ(receiverResults.messagesFailed, 0)
            << "Verification failures detected";
        EXPECT_EQ(outMetrics.getMessagesForwarded(), static_cast<uint64_t>(messageCount))
            << "Outbound gateway did not forward all messages";
        EXPECT_EQ(inMetrics.getMessagesForwarded(), static_cast<uint64_t>(messageCount))
            << "Inbound gateway did not forward all messages";

        if (receiverResults.messagesFailed == 0) {
            size_t totalBytes = messageCount * messageSize;
            std::cout << "[PASSED] All " << totalBytes << " bytes verified across "
                      << messageCount << " messages\n";
        } else {
            std::cout << "[FAILED] " << receiverResults.messagesFailed
                      << " messages failed verification\n";
            std::cout << "         First error: " << receiverResults.firstError << "\n";
        }
    }
};

// Test: Single message, 256 bytes
TEST_F(E2EIntegrityTest, SingleMessage_256B) {
    runE2ETest("SingleMessage_256B", 256, 1, e2e::PatternType::Sequential);
}

// Test: Single message, 4KB
TEST_F(E2EIntegrityTest, SingleMessage_4KB) {
    runE2ETest("SingleMessage_4KB", 4096, 1, e2e::PatternType::Sequential);
}

// Test: Single message, 64KB (multi-segment)
TEST_F(E2EIntegrityTest, SingleMessage_64KB) {
    runE2ETest("SingleMessage_64KB", 65536, 1, e2e::PatternType::Sequential);
}

// Test: Burst of 100 messages
TEST_F(E2EIntegrityTest, Burst_100Messages) {
    runE2ETest("Burst_100Messages", 256, 100, e2e::PatternType::Sequential);
}

// Test: Ordering verification with 50 messages
TEST_F(E2EIntegrityTest, OrderingVerification) {
    runE2ETest("OrderingVerification", 1024, 50, e2e::PatternType::Sequential);
}

// Test: Multiple sizes with checksum pattern
TEST_F(E2EIntegrityTest, MultipleSizes_Checksum) {
    runE2ETest("MultipleSizes_Checksum", 2048, 20, e2e::PatternType::Checksum);
}

// Test: Stress pattern (bit-flip detection)
TEST_F(E2EIntegrityTest, StressPattern) {
    runE2ETest("StressPattern", 1024, 50, e2e::PatternType::Stress);
}

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
