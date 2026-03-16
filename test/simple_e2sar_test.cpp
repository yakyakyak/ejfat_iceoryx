/**
 * @file simple_e2sar_test.cpp
 * @brief Simple E2SAR back-to-back test without iceoryx
 *
 * Tests E2SAR Segmenter -> Reassembler communication on localhost
 */

#include <e2sar.hpp>
#include <iostream>
#include <thread>
#include <chrono>
#include <cstring>
#include <atomic>

using namespace e2sar;

std::atomic<int> g_received{0};
std::atomic<bool> g_running{true};

void receiverThread(Reassembler* reassembler) {
    std::cout << "[Receiver] Thread started\n";

    uint8_t* eventBuf = nullptr;
    size_t eventLen;
    EventNum_t eventNum;
    uint16_t recDataId;

    while (g_running) {
        // Use recvEvent (blocking) with 100ms timeout instead of getEvent
        auto result = reassembler->recvEvent(&eventBuf, &eventLen, &eventNum, &recDataId, 100);

        if (result.has_error()) {
            // Error occurred
            std::cout << "[Receiver] Error: " << result.error().message() << "\\n";
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }

        int recvLen = result.value();

        if (recvLen > 0) {
            std::cout << "[Receiver] Got event: len=" << eventLen
                      << " eventNum=" << eventNum
                      << " dataId=" << recDataId << "\n";

            // Verify data
            bool valid = true;
            for (size_t i = 0; i < eventLen && i < 256; i++) {
                if (eventBuf[i] != (i & 0xFF)) {
                    valid = false;
                    break;
                }
            }

            if (valid) {
                std::cout << "[Receiver] Data validated OK\n";
                g_received++;
            } else {
                std::cout << "[Receiver] Data validation FAILED\n";
            }

            // eventBuf is managed by E2SAR, no delete needed for getEvent
        } else if (recvLen == -1) {
            // Timeout - no data
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

    std::cout << "[Receiver] Thread exiting\n";
}

int main() {
    std::cout << "===== E2SAR Back-to-Back Test =====\n";

    // Configuration
    std::string segUriString = "ejfat://test@127.0.0.1:9999/lb/1?sync=127.0.0.1:12345&data=127.0.0.1:10000";
    std::string reasUriString = "ejfat://test@127.0.0.1:9999/lb/1?sync=127.0.0.1:12345&data=127.0.0.1";
    uint16_t data_id = 0x0505;
    uint32_t event_src_id = 0x11223344;
    uint16_t listen_port = 10000;

    try {
        // Parse URIs
        EjfatURI segUri(segUriString, EjfatURI::TokenType::instance);
        EjfatURI reasUri(reasUriString, EjfatURI::TokenType::instance);
        std::cout << "[Setup] Parsed EJFAT URIs\n";

        // Configure Segmenter (sender)
        Segmenter::SegmenterFlags segmenter_flags;
        segmenter_flags.useCP = false;           // No control plane
        segmenter_flags.mtu = 1500;
        segmenter_flags.syncPeriodMs = 1000;
        segmenter_flags.numSendSockets = 1;
        segmenter_flags.sndSocketBufSize = 1048576;
        segmenter_flags.rateGbps = -1.0;

        Segmenter segmenter(segUri, data_id, event_src_id, segmenter_flags);
        std::cout << "[Sender] Created Segmenter\n";

        // Configure Reassembler (receiver)
        Reassembler::ReassemblerFlags reassembler_flags;
        reassembler_flags.useCP = false;            // No control plane
        reassembler_flags.withLBHeader = true;      // CRITICAL for back-to-back
        reassembler_flags.eventTimeout_ms = 500;
        reassembler_flags.rcvSocketBufSize = 1048576;

        auto data_ip = boost::asio::ip::make_address("127.0.0.1");
        Reassembler reassembler(reasUri, data_ip, listen_port, 1, reassembler_flags);
        std::cout << "[Receiver] Created Reassembler\n";

        // Start E2SAR components
        auto seg_result = segmenter.openAndStart();
        if (seg_result.has_error()) {
            std::cerr << "Failed to start Segmenter: " << seg_result.error().message() << "\n";
            return 1;
        }
        std::cout << "[Sender] Started\n";

        auto reas_result = reassembler.openAndStart();
        if (reas_result.has_error()) {
            std::cerr << "Failed to start Reassembler: " << reas_result.error().message() << "\n";
            return 1;
        }
        std::cout << "[Receiver] Started\n";

        // Wait for initialization
        std::this_thread::sleep_for(std::chrono::milliseconds(500));

        // Send test events
        const int num_events = 10;
        const size_t event_size = 256;

        std::cout << "\n[Test] Sending " << num_events << " events...\n";

        for (int i = 0; i < num_events; i++) {
            // Create test data
            std::vector<uint8_t> data(event_size);
            for (size_t j = 0; j < event_size; j++) {
                data[j] = j & 0xFF;
            }

            // Send event
            auto result = segmenter.addToSendQueue(data.data(), data.size());

            if (result.has_error()) {
                std::cerr << "[Sender] Failed to send event " << i << ": "
                          << result.error().message() << "\n";
            } else {
                std::cout << "[Sender] Sent event " << i << "\n";
            }

            // Small delay between sends
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }

        std::cout << "[Test] All events sent, waiting for reception...\n";

        // Wait a bit for reassembly to complete
        std::this_thread::sleep_for(std::chrono::milliseconds(500));

        // Receive events from the queue
        uint8_t* eventBuf = nullptr;
        size_t eventLen;
        EventNum_t eventNum;
        uint16_t recDataId;

        for (int i = 0; i < num_events; i++) {
            auto result = reassembler.getEvent(&eventBuf, &eventLen, &eventNum, &recDataId);

            if (result.has_error()) {
                std::cout << "[Receiver] Error: " << result.error().message() << "\n";
            } else if (result.value() == -1) {
                std::cout << "[Receiver] No message received (timeout)\n";
            } else {
                std::cout << "[Receiver] Got event: len=" << eventLen
                          << " eventNum=" << eventNum
                          << " dataId=" << recDataId << "\n";

                // Verify data
                bool valid = true;
                for (size_t j = 0; j < eventLen && j < 256; j++) {
                    if (eventBuf[j] != (j & 0xFF)) {
                        valid = false;
                        break;
                    }
                }

                if (valid) {
                    std::cout << "[Receiver] Data validated OK\n";
                    g_received++;
                } else {
                    std::cout << "[Receiver] Data validation FAILED\n";
                }
            }
        }

        // Get statistics
        auto send_stats = segmenter.getSendStats();
        auto recv_stats = reassembler.getStats();

        std::cout << "\n===== Statistics =====\n";
        std::cout << "Sender:\n";
        std::cout << "  Messages sent: " << send_stats.msgCnt << "\n";
        std::cout << "  Send errors: " << send_stats.errCnt << "\n";

        std::cout << "Receiver:\n";
        std::cout << "  Events received: " << recv_stats.eventSuccess << "\n";
        std::cout << "  Reassembly losses: " << recv_stats.reassemblyLoss << "\n";
        std::cout << "  Total packets: " << recv_stats.totalPackets << "\n";

        std::cout << "\n===== Test Result =====\n";
        std::cout << "Expected: " << num_events << " events\n";
        std::cout << "Received: " << g_received << " events\n";

        // Stop E2SAR components
        segmenter.stopThreads();
        reassembler.stopThreads();

        if (g_received == num_events) {
            std::cout << "\n✅ TEST PASSED\n";
            return 0;
        } else {
            std::cout << "\n❌ TEST FAILED (received " << g_received << "/" << num_events << ")\n";
            return 1;
        }

    } catch (const std::exception& e) {
        std::cerr << "Exception: " << e.what() << "\n";
        return 1;
    }
}
