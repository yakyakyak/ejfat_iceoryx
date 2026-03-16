#include "ejfat_iceoryx/gateway/E2sarToIceoryxGateway.hpp"
#include <iceoryx_posh/popo/untyped_publisher.hpp>
#include <iceoryx_posh/runtime/posh_runtime.hpp>
#include <e2sarDPReassembler.hpp>
#include <e2sarUtil.hpp>
#include <thread>
#include <atomic>
#include <iostream>
#include <cstring>

namespace ejfat_iceoryx {

struct E2sarToIceoryxGateway::Impl {
    Config config;
    std::atomic<bool> running{false};
    std::unique_ptr<std::thread> workerThread;
    GatewayMetrics metrics;
    std::string workerName;

    // E2SAR components
    std::unique_ptr<e2sar::EjfatURI> ejfatUri;
    std::unique_ptr<e2sar::Reassembler> reassembler;

    // iceoryx components
    std::unique_ptr<iox::popo::UntypedPublisher> publisher;

    Impl(const Config& cfg) : config(cfg) {}

    void workerLoop() {
        std::cout << "[E2SAR->IOX Gateway] Worker loop started, waiting for events...\n";
        int loopCount = 0;

        while (running.load(std::memory_order_relaxed)) {
            // Receive event from E2SAR
            uint8_t* eventBuf = nullptr;
            size_t eventLen = 0;
            uint64_t eventNum;  // EventNum_t is uint64_t
            uint16_t dataId;

            if (loopCount < 5) {
                std::cout << "[E2SAR->IOX Gateway] Loop " << loopCount
                          << ": Calling recvEvent with timeout="
                          << config.recvTimeout.count() << "ms\n";
            }

            auto result = reassembler->recvEvent(&eventBuf, &eventLen, &eventNum, &dataId, config.recvTimeout.count());

            if (result.has_error()) {
                // Error receiving
                std::cout << "[E2SAR->IOX Gateway] ERROR: recvEvent failed: "
                          << result.error().message() << "\n";
                metrics.recordError("E2SAR receive error: " + result.error().message());
                continue;
            }

            int recvLen = result.value();

            if (loopCount < 5 || recvLen >= 0) {
                std::cout << "[E2SAR->IOX Gateway] recvEvent returned: recvLen=" << recvLen
                          << " eventLen=" << eventLen
                          << " eventBuf=" << (void*)eventBuf << "\n";
            }

            if (recvLen == -1) {
                // Timeout - no data available
                loopCount++;
                continue;
            }

            // Check if we actually got event data (use eventLen, not recvLen!)
            if (eventLen == 0 || eventBuf == nullptr) {
                // Empty event - skip
                std::cout << "[E2SAR->IOX Gateway] ⚠️  Empty: eventLen=" << eventLen
                          << " eventBuf=" << (void*)eventBuf << "\n";
                loopCount++;
                continue;
            }

            // Valid event received
            std::cout << "[E2SAR->IOX Gateway] ✅ RECEIVED EVENT: len=" << eventLen
                      << " eventNum=" << eventNum
                      << " dataId=0x" << std::hex << dataId << std::dec << "\n";
            metrics.recordReceived(eventLen);
            loopCount++;

            // Publish to iceoryx
            publisher->loan(eventLen)
                .and_then([&](void* userPayload) {
                    std::memcpy(userPayload, eventBuf, eventLen);
                    publisher->publish(userPayload);
                    metrics.recordForwarded(eventLen);
                })
                .or_else([&](auto& error) {
                    metrics.recordError("iceoryx loan/publish failed");
                    metrics.recordDropped();
                });

            // E2SAR buffer is managed by reassembler, no delete needed
        }
    }

    bool initializeE2SAR() {
        try {
            std::cout << "[E2SAR->IOX Gateway] Initializing E2SAR...\n";
            std::cout << "[E2SAR->IOX Gateway] URI: " << config.ejfatUri << "\n";
            std::cout << "[E2SAR->IOX Gateway] DataIP: " << config.dataIp << "\n";
            std::cout << "[E2SAR->IOX Gateway] Port: " << config.startingPort << "\n";
            std::cout << "[E2SAR->IOX Gateway] withLBHeader: " << config.withLBHeader << "\n";
            std::cout << "[E2SAR->IOX Gateway] useCP: " << config.useCP << "\n";

            // Parse EJFAT URI
            ejfatUri = std::make_unique<e2sar::EjfatURI>(
                config.ejfatUri,
                e2sar::EjfatURI::TokenType::instance
            );
            std::cout << "[E2SAR->IOX Gateway] ✅ Parsed EJFAT URI\n";

            // Configure Reassembler flags
            e2sar::Reassembler::ReassemblerFlags rflags;
            rflags.useCP = config.useCP;
            rflags.withLBHeader = config.withLBHeader;
            rflags.eventTimeout_ms = config.eventTimeoutMs;
            rflags.rcvSocketBufSize = config.rcvSocketBufSize;

            // Determine IP address
            boost::asio::ip::address dataAddr;
            if (!config.dataIp.empty()) {
                dataAddr = boost::asio::ip::make_address(config.dataIp);
                std::cout << "[E2SAR->IOX Gateway] Using explicit IP: " << dataAddr << "\n";
            }

            // Create Reassembler
            if (config.dataIp.empty()) {
                std::cout << "[E2SAR->IOX Gateway] Creating Reassembler (auto-detect IP)...\n";
                // Auto-detect IP
                reassembler = std::make_unique<e2sar::Reassembler>(
                    *ejfatUri,
                    config.startingPort,
                    config.numRecvThreads,
                    rflags,
                    false  // v6 = false (use IPv4)
                );
            } else {
                std::cout << "[E2SAR->IOX Gateway] Creating Reassembler (explicit IP)...\n";
                // Explicit IP
                reassembler = std::make_unique<e2sar::Reassembler>(
                    *ejfatUri,
                    dataAddr,
                    config.startingPort,
                    config.numRecvThreads,
                    rflags
                );
            }
            std::cout << "[E2SAR->IOX Gateway] ✅ Created Reassembler\n";

            // Open and start
            std::cout << "[E2SAR->IOX Gateway] Calling openAndStart()...\n";
            auto result = reassembler->openAndStart();
            if (result.has_error()) {
                std::cerr << "[E2SAR->IOX Gateway] ❌ Failed to start E2SAR Reassembler: "
                         << result.error().message() << "\n";
                return false;
            }
            std::cout << "[E2SAR->IOX Gateway] ✅ Reassembler started successfully\n";

            return true;
        } catch (const std::exception& e) {
            std::cerr << "[E2SAR->IOX Gateway] ❌ E2SAR initialization exception: " << e.what() << "\n";
            return false;
        }
    }

    bool initializeIceoryx() {
        try {
            // Initialize runtime (only if not already initialized)
            try {
                iox::runtime::PoshRuntime::initRuntime(
                    iox::RuntimeName_t(iox::cxx::TruncateToCapacity, config.runtimeName.c_str())
                );
            } catch (const std::exception& e) {
                // Runtime may already be initialized, which is fine
                std::cerr << "iceoryx runtime init note: " << e.what() << "\n";
            }

            // Create publisher
            publisher = std::make_unique<iox::popo::UntypedPublisher>(
                config.publication.toIceoryx(),
                iox::popo::PublisherOptions{config.historyCapacity}
            );

            publisher->offer();

            return true;
        } catch (const std::exception& e) {
            std::cerr << "iceoryx initialization failed: " << e.what() << "\n";
            return false;
        }
    }
};

// Constructor
E2sarToIceoryxGateway::E2sarToIceoryxGateway(const Config& config)
    : pImpl_(std::make_unique<Impl>(config)) {
}

// Destructor
E2sarToIceoryxGateway::~E2sarToIceoryxGateway() {
    stop();
}

// Register worker
bool E2sarToIceoryxGateway::registerWorker(const std::string& nodeName) {
    if (!pImpl_->reassembler) {
        std::cerr << "Cannot register worker: reassembler not initialized\n";
        return false;
    }

    pImpl_->workerName = nodeName;

    if (pImpl_->config.useCP) {
        auto result = pImpl_->reassembler->registerWorker(nodeName);
        if (result.has_error()) {
            std::cerr << "Worker registration failed: " << result.error().message() << "\n";
            return false;
        }
    }

    return true;
}

// Start
bool E2sarToIceoryxGateway::start() {
    if (pImpl_->running.load()) {
        std::cerr << "Gateway already running\n";
        return false;
    }

    // Initialize E2SAR
    if (!pImpl_->initializeE2SAR()) {
        return false;
    }

    // Initialize iceoryx
    if (!pImpl_->initializeIceoryx()) {
        return false;
    }

    // Start worker thread
    pImpl_->running.store(true);
    pImpl_->workerThread = std::make_unique<std::thread>([this]() {
        pImpl_->workerLoop();
    });

    return true;
}

// Stop
void E2sarToIceoryxGateway::stop() {
    if (!pImpl_->running.load()) {
        return;
    }

    pImpl_->running.store(false);

    // Join worker thread
    if (pImpl_->workerThread && pImpl_->workerThread->joinable()) {
        pImpl_->workerThread->join();
    }

    // Deregister worker
    if (pImpl_->reassembler && pImpl_->config.useCP && !pImpl_->workerName.empty()) {
        pImpl_->reassembler->deregisterWorker();
    }

    // Stop E2SAR threads
    if (pImpl_->reassembler) {
        pImpl_->reassembler->stopThreads();
    }

    // Clean up iceoryx resources
    if (pImpl_->publisher) {
        pImpl_->publisher->stopOffer();
    }
    pImpl_->publisher.reset();
}

// Is running
bool E2sarToIceoryxGateway::isRunning() const {
    return pImpl_->running.load();
}

// Get metrics
const GatewayMetrics& E2sarToIceoryxGateway::getMetrics() const {
    return pImpl_->metrics;
}

} // namespace ejfat_iceoryx
