/**
 * @file test_loopback.cpp
 * @brief Integration test for loopback pipeline
 *
 * Tests full pipeline: iceoryx publisher -> IceoryxToE2sarGateway -> E2SAR Segmenter
 * -> localhost UDP -> E2SAR Reassembler -> E2sarToIceoryxGateway -> iceoryx subscriber
 */

#include <ejfat_iceoryx/ejfat_iceoryx.hpp>
#include <iceoryx_posh/popo/untyped_publisher.hpp>
#include <iceoryx_posh/popo/untyped_subscriber.hpp>
#include <iceoryx_posh/runtime/posh_runtime.hpp>
#include <gtest/gtest.h>
#include <thread>
#include <chrono>
#include <cstring>

class LoopbackTest : public ::testing::Test {
protected:
    void SetUp() override {
        // Initialize iceoryx runtime
        iox::runtime::PoshRuntime::initRuntime(
            iox::RuntimeName_t(iox::cxx::TruncateToCapacity, "LoopbackTest")
        );
    }

    void TearDown() override {
        // Clean up
    }
};

TEST_F(LoopbackTest, BasicLoopback) {
    // Configure outbound gateway (iceoryx -> E2SAR)
    ejfat_iceoryx::IceoryxToE2sarGateway::Config outConfig;
    outConfig.ejfatUri = "ejfat://test@127.0.0.1:9999/lb/1?sync=127.0.0.1:12345&data=127.0.0.1:10000";
    outConfig.dataId = 0x0505;  // Same as simple_e2sar_test
    outConfig.eventSrcId = 0x11223344;  // Same as simple_e2sar_test
    outConfig.useCP = false;
    outConfig.mtu = 1500;
    outConfig.runtimeName = "LoopbackTest";  // Same runtime
    outConfig.subscriptions = {{"Test", "Source", "Data"}};

    // Configure inbound gateway (E2SAR -> iceoryx)
    ejfat_iceoryx::E2sarToIceoryxGateway::Config inConfig;
    inConfig.ejfatUri = "ejfat://test@127.0.0.1:9999/lb/1?sync=127.0.0.1:12345&data=127.0.0.1";
    inConfig.dataIp = "127.0.0.1";
    inConfig.startingPort = 10000;
    inConfig.numRecvThreads = 1;
    inConfig.useCP = false;
    inConfig.withLBHeader = true;  // CRITICAL for back-to-back
    inConfig.runtimeName = "LoopbackTest";  // Same runtime
    inConfig.publication = {"Test", "Sink", "Data"};

    // Create gateways
    ejfat_iceoryx::IceoryxToE2sarGateway outGateway(outConfig);
    ejfat_iceoryx::E2sarToIceoryxGateway inGateway(inConfig);

    // Start gateways
    std::cout << "Starting outbound gateway (iceoryx -> E2SAR)...\n";
    ASSERT_TRUE(outGateway.start()) << "Failed to start outbound gateway";
    std::cout << "Starting inbound gateway (E2SAR -> iceoryx)...\n";
    ASSERT_TRUE(inGateway.start()) << "Failed to start inbound gateway";
    std::cout << "Both gateways started successfully\n";

    // Give gateways time to initialize (E2SAR needs time to bind sockets)
    std::this_thread::sleep_for(std::chrono::milliseconds(500));

    // Create test publisher and subscriber
    iox::popo::UntypedPublisher publisher(
        iox::capro::ServiceDescription{"Test", "Source", "Data"}
    );
    publisher.offer();

    iox::popo::UntypedSubscriber subscriber(
        iox::capro::ServiceDescription{"Test", "Sink", "Data"}
    );

    // Give time for discovery
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    // Send test messages
    const int numMessages = 10;
    const size_t messageSize = 256;

    for (int i = 0; i < numMessages; i++) {
        publisher.loan(messageSize)
            .and_then([i, &publisher](void* userPayload) {
                // Fill with test data
                uint8_t* data = static_cast<uint8_t*>(userPayload);
                for (size_t j = 0; j < 256; j++) {
                    data[j] = (i * 256 + j) & 0xFF;
                }
                publisher.publish(userPayload);
            })
            .or_else([](auto& error) {
                FAIL() << "Failed to loan memory";
            });

        // Small delay between messages
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    // Wait for messages to propagate through the pipeline
    std::this_thread::sleep_for(std::chrono::seconds(2));

    // Verify reception
    int receivedCount = 0;
    int attempts = 0;
    const int maxAttempts = 30;  // 3 seconds total

    while (receivedCount < numMessages && attempts < maxAttempts) {
        if (subscriber.hasData()) {
            subscriber.take()
                .and_then([&receivedCount](const void* userPayload) {
                    const uint8_t* data = static_cast<const uint8_t*>(userPayload);

                    // Verify data integrity
                    for (size_t j = 0; j < 256; j++) {
                        uint8_t expected = (receivedCount * 256 + j) & 0xFF;
                        EXPECT_EQ(data[j], expected)
                            << "Data mismatch at message " << receivedCount << ", byte " << j;
                    }

                    receivedCount++;
                })
                .or_else([](auto& error) {
                    // No more data
                });
        } else {
            // Wait a bit for data
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            attempts++;
        }
    }

    // Check metrics
    const auto& outMetrics = outGateway.getMetrics();
    const auto& inMetrics = inGateway.getMetrics();

    std::cout << "Outbound gateway: Received=" << outMetrics.getMessagesReceived()
              << " Forwarded=" << outMetrics.getMessagesForwarded()
              << " Dropped=" << outMetrics.getMessagesDropped() << "\n";
    std::cout << "Inbound gateway: Received=" << inMetrics.getMessagesReceived()
              << " Forwarded=" << inMetrics.getMessagesForwarded()
              << " Dropped=" << inMetrics.getMessagesDropped() << "\n";
    std::cout << "Test received: " << receivedCount << " messages\n";

    // Verify we received all messages
    EXPECT_EQ(receivedCount, numMessages) << "Did not receive all messages";
    EXPECT_EQ(outMetrics.getMessagesForwarded(), static_cast<uint64_t>(numMessages))
        << "Outbound gateway did not forward all messages";
    EXPECT_EQ(inMetrics.getMessagesForwarded(), static_cast<uint64_t>(numMessages))
        << "Inbound gateway did not forward all messages";

    // Stop gateways
    outGateway.stop();
    inGateway.stop();
}

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
