#include "ejfat_iceoryx/gateway/IceoryxToE2sarGateway.hpp"
#include <iceoryx_posh/popo/untyped_subscriber.hpp>
#include <iceoryx_posh/popo/wait_set.hpp>
#include <iceoryx_posh/runtime/posh_runtime.hpp>
#include <iceoryx_posh/mepoo/chunk_header.hpp>
#include <e2sarDPSegmenter.hpp>
#include <e2sarUtil.hpp>
#include <thread>
#include <atomic>
#include <iostream>
#include <cstring>

namespace ejfat_iceoryx {

struct IceoryxToE2sarGateway::Impl {
    Config config;
    std::atomic<bool> running{false};
    std::unique_ptr<std::thread> workerThread;
    GatewayMetrics metrics;

    // E2SAR components
    std::unique_ptr<e2sar::EjfatURI> ejfatUri;
    std::unique_ptr<e2sar::Segmenter> segmenter;

    // iceoryx components
    std::vector<std::unique_ptr<iox::popo::UntypedSubscriber>> subscribers;
    std::unique_ptr<iox::popo::WaitSet<>> waitSet;

    Impl(const Config& cfg) : config(cfg) {}

    void workerLoop() {
        while (running.load(std::memory_order_relaxed)) {
            // Wait for data on any subscribed topic
            auto notificationVector = waitSet->timedWait(iox::units::Duration(config.pollTimeout));

            for (auto& notification : notificationVector) {
                // Find which subscriber triggered
                for (auto& subscriber : subscribers) {
                    if (notification->doesOriginateFrom(subscriber.get())) {
                        processSubscriber(*subscriber);
                        break;
                    }
                }
            }
        }
    }

    void processSubscriber(iox::popo::UntypedSubscriber& subscriber) {
        static int msgCount = 0;
        while (subscriber.hasData()) {
            subscriber.take().and_then([this, &subscriber](const void* userPayload) {
                // Get actual payload size from chunk header
                const auto* chunkHeader = iox::mepoo::ChunkHeader::fromUserPayload(userPayload);
                uint32_t payloadSize = chunkHeader ? chunkHeader->userPayloadSize() : 0;

                if (payloadSize == 0) {
                    std::cout << "[IOX->E2SAR Gateway] ❌ Invalid payload size\n";
                    metrics.recordError("Invalid payload size");
                    metrics.recordDropped();
                    return;
                }

                metrics.recordReceived(payloadSize);

                std::cout << "[IOX->E2SAR Gateway] Received iceoryx message #" << msgCount
                          << " size=" << payloadSize << " bytes\n";

                // Send via E2SAR Segmenter
                // E2SAR API takes non-const pointer but doesn't modify the data
                auto result = segmenter->sendEvent(
                    const_cast<uint8_t*>(static_cast<const uint8_t*>(userPayload)),
                    payloadSize,
                    0,  // eventNum (could be incremented)
                    config.dataId,
                    0   // entropy
                );

                if (result.has_error()) {
                    std::cout << "[IOX->E2SAR Gateway] ❌ sendEvent FAILED: "
                              << result.error().message() << "\n";
                    metrics.recordError("E2SAR send failed: " + result.error().message());
                    metrics.recordDropped();
                } else {
                    std::cout << "[IOX->E2SAR Gateway] ✅ Sent to E2SAR (message #" << msgCount
                              << ") dataId=0x" << std::hex << config.dataId << std::dec << "\n";
                    metrics.recordForwarded(payloadSize);
                }
                msgCount++;

                // iceoryx 2.x automatically releases when lambda exits
            }).or_else([this](auto& error) {
                if (error != iox::popo::ChunkReceiveResult::NO_CHUNK_AVAILABLE) {
                    std::cout << "[IOX->E2SAR Gateway] iceoryx receive error\n";
                    metrics.recordError("iceoryx receive error");
                }
            });
        }
    }

    bool initializeE2SAR() {
        try {
            // Parse EJFAT URI
            ejfatUri = std::make_unique<e2sar::EjfatURI>(
                config.ejfatUri,
                e2sar::EjfatURI::TokenType::instance
            );

            // Configure Segmenter flags
            e2sar::Segmenter::SegmenterFlags sflags;
            sflags.useCP = config.useCP;
            sflags.mtu = config.mtu;
            sflags.syncPeriodMs = config.syncPeriodMs;
            sflags.numSendSockets = config.numSendSockets;
            sflags.sndSocketBufSize = config.sndSocketBufSize;
            sflags.rateGbps = config.rateGbps;

            // Create Segmenter
            segmenter = std::make_unique<e2sar::Segmenter>(
                *ejfatUri,
                config.dataId,
                config.eventSrcId,
                sflags
            );

            // Open and start
            auto result = segmenter->openAndStart();
            if (result.has_error()) {
                std::cerr << "Failed to start E2SAR Segmenter: "
                         << result.error().message() << "\n";
                return false;
            }

            return true;
        } catch (const std::exception& e) {
            std::cerr << "E2SAR initialization failed: " << e.what() << "\n";
            return false;
        }
    }

    bool initializeIceoryx() {
        try {
            // Initialize runtime (only if not already initialized)
            // Note: In production, caller should initialize runtime before creating gateway
            try {
                iox::runtime::PoshRuntime::initRuntime(
                    iox::RuntimeName_t(iox::cxx::TruncateToCapacity, config.runtimeName.c_str())
                );
            } catch (const std::exception& e) {
                // Runtime may already be initialized, which is fine
                std::cerr << "iceoryx runtime init note: " << e.what() << "\n";
            }

            // Create WaitSet
            waitSet = std::make_unique<iox::popo::WaitSet<>>();

            // Create subscribers
            for (const auto& desc : config.subscriptions) {
                auto subscriber = std::make_unique<iox::popo::UntypedSubscriber>(
                    desc.toIceoryx()
                );

                // Attach to WaitSet
                waitSet->attachEvent(*subscriber,
                                    iox::popo::SubscriberEvent::DATA_RECEIVED).or_else([](auto) {
                    std::cerr << "Failed to attach subscriber to WaitSet\n";
                });

                subscribers.push_back(std::move(subscriber));
            }

            if (subscribers.empty()) {
                std::cerr << "No subscriptions configured\n";
                return false;
            }

            return true;
        } catch (const std::exception& e) {
            std::cerr << "iceoryx initialization failed: " << e.what() << "\n";
            return false;
        }
    }
};

// Constructor
IceoryxToE2sarGateway::IceoryxToE2sarGateway(const Config& config)
    : pImpl_(std::make_unique<Impl>(config)) {
}

// Destructor
IceoryxToE2sarGateway::~IceoryxToE2sarGateway() {
    stop();
}

// Start
bool IceoryxToE2sarGateway::start() {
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
void IceoryxToE2sarGateway::stop() {
    if (!pImpl_->running.load()) {
        return;
    }

    pImpl_->running.store(false);

    // Join worker thread
    if (pImpl_->workerThread && pImpl_->workerThread->joinable()) {
        pImpl_->workerThread->join();
    }

    // Stop E2SAR threads
    if (pImpl_->segmenter) {
        pImpl_->segmenter->stopThreads();
    }

    // Clean up iceoryx resources
    pImpl_->subscribers.clear();
    pImpl_->waitSet.reset();
}

// Is running
bool IceoryxToE2sarGateway::isRunning() const {
    return pImpl_->running.load();
}

// Add subscription (placeholder - requires dynamic WaitSet management)
bool IceoryxToE2sarGateway::addSubscription(const ServiceDescription& service) {
    // TODO: Implement dynamic subscription
    // This requires detaching/reattaching WaitSet which is complex
    std::cerr << "Dynamic subscription not yet implemented\n";
    return false;
}

// Remove subscription
bool IceoryxToE2sarGateway::removeSubscription(const ServiceDescription& service) {
    // TODO: Implement dynamic unsubscription
    std::cerr << "Dynamic unsubscription not yet implemented\n";
    return false;
}

// Get metrics
const GatewayMetrics& IceoryxToE2sarGateway::getMetrics() const {
    return pImpl_->metrics;
}

} // namespace ejfat_iceoryx
