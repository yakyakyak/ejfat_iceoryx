/**
 * @file test_e2e_multipath_integrity.cpp
 * @brief GoogleTest driver for multi-path parallel E2E data integrity tests
 *
 * Tests parallel data paths where:
 * - One sender publishes data to iceoryx topic {"E2E","Source","Data"}
 * - Two outbound gateways subscribe (fan-out)
 * - Data flows through two independent E2SAR paths
 * - Two inbound gateways publish to separate topics
 * - Two checkers verify data independently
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

class E2EMultiPathTest : public ::testing::Test {
protected:
    std::string testDir;

    // Path 1 gateways
    std::unique_ptr<ejfat_iceoryx::IceoryxToE2sarGateway> outGateway1;
    std::unique_ptr<ejfat_iceoryx::E2sarToIceoryxGateway> inGateway1;

    // Path 2 gateways
    std::unique_ptr<ejfat_iceoryx::IceoryxToE2sarGateway> outGateway2;
    std::unique_ptr<ejfat_iceoryx::E2sarToIceoryxGateway> inGateway2;

    void SetUp() override {
        // Initialize iceoryx runtime
        iox::runtime::PoshRuntime::initRuntime(
            iox::RuntimeName_t(iox::cxx::TruncateToCapacity, "E2E_MultiPath_Driver")
        );

        // Create test directory
        testDir = "/tmp/e2e_multipath_test";
        fs::remove_all(testDir);
        fs::create_directories(testDir);
    }

    void TearDown() override {
        // Stop all gateways if running
        if (outGateway1) outGateway1->stop();
        if (inGateway1) inGateway1->stop();
        if (outGateway2) outGateway2->stop();
        if (inGateway2) inGateway2->stop();

        // Clean up test directory
        fs::remove_all(testDir);
    }

    /**
     * Setup and start all 4 gateways (2 paths)
     */
    bool setupGateways() {
        // ===== PATH 1 GATEWAYS =====

        // Configure outbound gateway 1 (iceoryx -> E2SAR)
        ejfat_iceoryx::IceoryxToE2sarGateway::Config outConfig1;
        outConfig1.ejfatUri = "ejfat://e2e@127.0.0.1:9999/lb/1?sync=127.0.0.1:12345&data=127.0.0.1:10000";
        outConfig1.dataId = 0xE2E1;  // Unique data_id for path 1
        outConfig1.eventSrcId = 0x11111111;  // Unique event source ID
        outConfig1.useCP = false;  // EJFAT direct mode
        outConfig1.mtu = 1500;
        outConfig1.runtimeName = "E2E_OutGw1";  // Unique runtime name
        outConfig1.subscriptions = {{"E2E", "Source", "Data"}};

        // Configure inbound gateway 1 (E2SAR -> iceoryx)
        ejfat_iceoryx::E2sarToIceoryxGateway::Config inConfig1;
        inConfig1.ejfatUri = "ejfat://e2e@127.0.0.1:9999/lb/1?sync=127.0.0.1:12345&data=127.0.0.1";
        inConfig1.withLBHeader = true;  // Match outbound
        inConfig1.dataIp = "127.0.0.1";
        inConfig1.startingPort = 10000;  // Match outbound data port
        inConfig1.numRecvThreads = 1;
        inConfig1.useCP = false;
        inConfig1.runtimeName = "E2E_InGw1";  // Unique runtime name
        inConfig1.publication = {"E2E", "Sink1", "Data"};  // Unique sink

        // ===== PATH 2 GATEWAYS =====

        // Configure outbound gateway 2 (iceoryx -> E2SAR)
        ejfat_iceoryx::IceoryxToE2sarGateway::Config outConfig2;
        outConfig2.ejfatUri = "ejfat://e2e@127.0.0.1:9999/lb/1?sync=127.0.0.1:12345&data=127.0.0.1:10100";
        outConfig2.dataId = 0xE2E2;  // Unique data_id for path 2
        outConfig2.eventSrcId = 0x22222222;  // Unique event source ID
        outConfig2.useCP = false;  // EJFAT direct mode
        outConfig2.mtu = 1500;
        outConfig2.runtimeName = "E2E_OutGw2";  // Unique runtime name
        outConfig2.subscriptions = {{"E2E", "Source", "Data"}};

        // Configure inbound gateway 2 (E2SAR -> iceoryx)
        ejfat_iceoryx::E2sarToIceoryxGateway::Config inConfig2;
        inConfig2.ejfatUri = "ejfat://e2e@127.0.0.1:9999/lb/1?sync=127.0.0.1:12345&data=127.0.0.1";
        inConfig2.withLBHeader = true;  // Match outbound
        inConfig2.dataIp = "127.0.0.1";
        inConfig2.startingPort = 10100;  // Non-overlapping port range
        inConfig2.numRecvThreads = 1;
        inConfig2.useCP = false;
        inConfig2.runtimeName = "E2E_InGw2";  // Unique runtime name
        inConfig2.publication = {"E2E", "Sink2", "Data"};  // Unique sink

        // Create all gateways
        outGateway1 = std::make_unique<ejfat_iceoryx::IceoryxToE2sarGateway>(outConfig1);
        inGateway1 = std::make_unique<ejfat_iceoryx::E2sarToIceoryxGateway>(inConfig1);
        outGateway2 = std::make_unique<ejfat_iceoryx::IceoryxToE2sarGateway>(outConfig2);
        inGateway2 = std::make_unique<ejfat_iceoryx::E2sarToIceoryxGateway>(inConfig2);

        // Start all gateways
        std::cout << "[Gateway] Starting 4 gateways (2 outbound, 2 inbound)...\n";

        if (!outGateway1->start()) {
            std::cerr << "[Gateway] Failed to start outbound gateway 1\n";
            return false;
        }
        std::cout << "[Gateway] Outbound gateway 1 started (port 10000)\n";

        if (!inGateway1->start()) {
            std::cerr << "[Gateway] Failed to start inbound gateway 1\n";
            return false;
        }
        std::cout << "[Gateway] Inbound gateway 1 started (Sink1)\n";

        if (!outGateway2->start()) {
            std::cerr << "[Gateway] Failed to start outbound gateway 2\n";
            return false;
        }
        std::cout << "[Gateway] Outbound gateway 2 started (port 10100)\n";

        if (!inGateway2->start()) {
            std::cerr << "[Gateway] Failed to start inbound gateway 2\n";
            return false;
        }
        std::cout << "[Gateway] Inbound gateway 2 started (Sink2)\n";

        // Give gateways time to initialize
        std::this_thread::sleep_for(std::chrono::milliseconds(500));

        // Signal gateway ready
        e2e::touchFile(testDir + "/gateway_ready");

        std::cout << "[Gateway] All 4 gateways started successfully\n";
        return true;
    }

    /**
     * Run a complete multi-path E2E test
     */
    void runMultiPathTest(const std::string& testName,
                          size_t messageSize,
                          size_t messageCount,
                          e2e::PatternType pattern) {

        std::cout << "\n=== E2E Multi-Path Test: " << testName << " ===\n";

        // Write test parameters
        e2e::TestParams params;
        params.testName = testName;
        params.messageSize = messageSize;
        params.messageCount = messageCount;
        params.pattern = pattern;
        params.receiverCount = 2;  // Two receivers for multi-path

        ASSERT_TRUE(e2e::writeParams(params, testDir + "/params.txt"))
            << "Failed to write test parameters";

        // Setup gateways
        ASSERT_TRUE(setupGateways()) << "Failed to setup gateways";

        // Get executable paths (build directory)
        std::string buildDir = CMAKE_BINARY_DIR;
        std::string senderExe = buildDir + "/e2e_sender";
        std::string receiverExe = buildDir + "/e2e_receiver";

        // Fork receiver 1 (Sink1)
        pid_t receiver1Pid = fork();
        ASSERT_NE(receiver1Pid, -1) << "Failed to fork receiver 1";

        if (receiver1Pid == 0) {
            // Child process: run receiver with sink_id "Sink1"
            execl(receiverExe.c_str(), "e2e_receiver", testDir.c_str(), "Sink1", nullptr);
            std::cerr << "[Test] Failed to exec receiver 1: " << receiverExe << "\n";
            exit(1);
        }

        // Fork receiver 2 (Sink2)
        pid_t receiver2Pid = fork();
        ASSERT_NE(receiver2Pid, -1) << "Failed to fork receiver 2";

        if (receiver2Pid == 0) {
            // Child process: run receiver with sink_id "Sink2"
            execl(receiverExe.c_str(), "e2e_receiver", testDir.c_str(), "Sink2", nullptr);
            std::cerr << "[Test] Failed to exec receiver 2: " << receiverExe << "\n";
            exit(1);
        }

        // Wait for both receivers to be ready
        ASSERT_TRUE(e2e::waitForFile(testDir + "/receiver_Sink1_ready", 30))
            << "Receiver 1 (Sink1) did not signal ready";
        std::cout << "[Sync] Receiver 1 (Sink1) ready\n";

        ASSERT_TRUE(e2e::waitForFile(testDir + "/receiver_Sink2_ready", 30))
            << "Receiver 2 (Sink2) did not signal ready";
        std::cout << "[Sync] Receiver 2 (Sink2) ready\n";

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

        // Wait for all processes to complete
        int senderStatus, receiver1Status, receiver2Status;
        ASSERT_EQ(waitpid(senderPid, &senderStatus, 0), senderPid)
            << "Failed to wait for sender";
        ASSERT_EQ(waitpid(receiver1Pid, &receiver1Status, 0), receiver1Pid)
            << "Failed to wait for receiver 1";
        ASSERT_EQ(waitpid(receiver2Pid, &receiver2Status, 0), receiver2Pid)
            << "Failed to wait for receiver 2";

        ASSERT_TRUE(WIFEXITED(senderStatus) && WEXITSTATUS(senderStatus) == 0)
            << "Sender process failed";
        ASSERT_TRUE(WIFEXITED(receiver1Status) && WEXITSTATUS(receiver1Status) == 0)
            << "Receiver 1 process failed";
        ASSERT_TRUE(WIFEXITED(receiver2Status) && WEXITSTATUS(receiver2Status) == 0)
            << "Receiver 2 process failed";

        // Read results from all processes
        e2e::SenderResults senderResults;
        e2e::ReceiverResults receiver1Results;
        e2e::ReceiverResults receiver2Results;

        ASSERT_TRUE(e2e::readSenderResults(testDir + "/sender_results.txt", senderResults))
            << "Failed to read sender results";
        ASSERT_TRUE(e2e::readReceiverResults(testDir + "/receiver_Sink1_results.txt", receiver1Results))
            << "Failed to read receiver 1 results";
        ASSERT_TRUE(e2e::readReceiverResults(testDir + "/receiver_Sink2_results.txt", receiver2Results))
            << "Failed to read receiver 2 results";

        // Get gateway metrics
        const auto& outMetrics1 = outGateway1->getMetrics();
        const auto& inMetrics1 = inGateway1->getMetrics();
        const auto& outMetrics2 = outGateway2->getMetrics();
        const auto& inMetrics2 = inGateway2->getMetrics();

        // Print summary
        std::cout << "[Results] Sender: Sent=" << senderResults.messagesSent << "\n";
        std::cout << "[Results] Path 1 (Sink1): Received=" << receiver1Results.messagesReceived
                  << ", Verified=" << receiver1Results.messagesVerified
                  << ", Failed=" << receiver1Results.messagesFailed << "\n";
        std::cout << "[Results] Path 2 (Sink2): Received=" << receiver2Results.messagesReceived
                  << ", Verified=" << receiver2Results.messagesVerified
                  << ", Failed=" << receiver2Results.messagesFailed << "\n";
        std::cout << "[Metrics] OutGw1: " << outMetrics1.getMessagesForwarded()
                  << ", InGw1: " << inMetrics1.getMessagesForwarded()
                  << ", OutGw2: " << outMetrics2.getMessagesForwarded()
                  << ", InGw2: " << inMetrics2.getMessagesForwarded() << "\n";

        // Verify sender results
        EXPECT_EQ(senderResults.messagesSent, messageCount)
            << "Sender did not send all messages";

        // Verify Path 1 results
        EXPECT_EQ(receiver1Results.messagesReceived, messageCount)
            << "Path 1: Receiver did not receive all messages";
        EXPECT_EQ(receiver1Results.messagesVerified, messageCount)
            << "Path 1: Not all messages verified. First error: " << receiver1Results.firstError;
        EXPECT_EQ(receiver1Results.messagesFailed, 0)
            << "Path 1: Verification failures detected";

        // Verify Path 2 results
        EXPECT_EQ(receiver2Results.messagesReceived, messageCount)
            << "Path 2: Receiver did not receive all messages";
        EXPECT_EQ(receiver2Results.messagesVerified, messageCount)
            << "Path 2: Not all messages verified. First error: " << receiver2Results.firstError;
        EXPECT_EQ(receiver2Results.messagesFailed, 0)
            << "Path 2: Verification failures detected";

        // Verify gateway metrics
        EXPECT_EQ(outMetrics1.getMessagesForwarded(), static_cast<uint64_t>(messageCount))
            << "Outbound gateway 1 did not forward all messages";
        EXPECT_EQ(inMetrics1.getMessagesForwarded(), static_cast<uint64_t>(messageCount))
            << "Inbound gateway 1 did not forward all messages";
        EXPECT_EQ(outMetrics2.getMessagesForwarded(), static_cast<uint64_t>(messageCount))
            << "Outbound gateway 2 did not forward all messages";
        EXPECT_EQ(inMetrics2.getMessagesForwarded(), static_cast<uint64_t>(messageCount))
            << "Inbound gateway 2 did not forward all messages";

        // Final status
        if (receiver1Results.messagesFailed == 0 && receiver2Results.messagesFailed == 0) {
            size_t totalBytes = messageCount * messageSize;
            std::cout << "[PASSED] All " << totalBytes << " bytes verified on BOTH paths ("
                      << messageCount << " messages each)\n";
        } else {
            std::cout << "[FAILED] Verification failures detected\n";
            if (receiver1Results.messagesFailed > 0) {
                std::cout << "         Path 1 first error: " << receiver1Results.firstError << "\n";
            }
            if (receiver2Results.messagesFailed > 0) {
                std::cout << "         Path 2 first error: " << receiver2Results.firstError << "\n";
            }
        }
    }
};

// Test: Basic dual-path verification
TEST_F(E2EMultiPathTest, MultiPath_Basic) {
    runMultiPathTest("MultiPath_Basic", 256, 10, e2e::PatternType::Sequential);
}

// Test: Burst handling on parallel paths
TEST_F(E2EMultiPathTest, MultiPath_Burst) {
    runMultiPathTest("MultiPath_Burst", 256, 100, e2e::PatternType::Sequential);
}

// Test: Multi-segment across both paths
TEST_F(E2EMultiPathTest, MultiPath_LargeMsg) {
    runMultiPathTest("MultiPath_LargeMsg", 65536, 10, e2e::PatternType::Sequential);
}

// Test: CRC verification both paths
TEST_F(E2EMultiPathTest, MultiPath_Checksum) {
    runMultiPathTest("MultiPath_Checksum", 2048, 50, e2e::PatternType::Checksum);
}

// Test: Bit-flip detection dual path
TEST_F(E2EMultiPathTest, MultiPath_Stress) {
    runMultiPathTest("MultiPath_Stress", 1024, 100, e2e::PatternType::Stress);
}

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
