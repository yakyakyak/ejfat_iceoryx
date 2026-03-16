/**
 * @file iox_to_e2sar_gw.cpp
 * @brief Standalone iceoryx to E2SAR gateway application
 */

#include <ejfat_iceoryx/ejfat_iceoryx.hpp>
#include <iostream>
#include <csignal>
#include <atomic>
#include <thread>

static std::atomic<bool> g_running{true};

void signalHandler(int) {
    g_running = false;
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <config.yaml>\n";
        return 1;
    }

    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);

    std::cout << "iceoryx -> E2SAR Gateway\n";
    std::cout << "Loading config from: " << argv[1] << "\n";

    // Load configuration
    auto configOpt = ejfat_iceoryx::GatewayConfig::loadFromFile(argv[1]);
    if (!configOpt) {
        std::cerr << "Failed to load configuration\n";
        return 1;
    }

    auto& config = *configOpt;

    // Create gateway config
    ejfat_iceoryx::IceoryxToE2sarGateway::Config gwConfig;
    gwConfig.ejfatUri = config.ejfatUri;
    gwConfig.dataId = config.segmenterConfig.dataId;
    gwConfig.eventSrcId = config.segmenterConfig.eventSrcId;
    gwConfig.useCP = config.segmenterConfig.useCP;
    gwConfig.mtu = config.segmenterConfig.mtu;
    gwConfig.syncPeriodMs = config.segmenterConfig.syncPeriodMs;
    gwConfig.numSendSockets = config.segmenterConfig.numSendSockets;
    gwConfig.sndSocketBufSize = config.segmenterConfig.sndSocketBufSize;
    gwConfig.rateGbps = config.segmenterConfig.rateGbps;
    gwConfig.runtimeName = config.iceoryxConfig.runtimeName;
    gwConfig.subscriptions = config.iceoryxConfig.subscriptions;

    // Create and start gateway
    ejfat_iceoryx::IceoryxToE2sarGateway gateway(gwConfig);

    if (!gateway.start()) {
        std::cerr << "Failed to start gateway\n";
        return 1;
    }

    std::cout << "Gateway started successfully\n";
    std::cout << "Subscriptions:\n";
    for (const auto& sub : gwConfig.subscriptions) {
        std::cout << "  - " << sub.toString() << "\n";
    }
    std::cout << "Forwarding to: " << gwConfig.ejfatUri << "\n";
    std::cout << "Press Ctrl+C to stop\n\n";

    // Main monitoring loop
    auto lastPrint = std::chrono::steady_clock::now();
    while (g_running && gateway.isRunning()) {
        std::this_thread::sleep_for(std::chrono::seconds(1));

        auto now = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - lastPrint).count();

        if (elapsed >= 5) {
            auto metrics = gateway.getMetrics();
            std::cout << "Status: "
                      << "Received=" << metrics.getMessagesReceived()
                      << " Forwarded=" << metrics.getMessagesForwarded()
                      << " Dropped=" << metrics.getMessagesDropped()
                      << " Rate=" << static_cast<int>(metrics.getMessagesPerSecond()) << " msg/s"
                      << " Throughput=" << (metrics.getBytesPerSecond() / 1e6) << " MB/s"
                      << " Errors=" << metrics.getErrorCount()
                      << "\n";
            lastPrint = now;
        }
    }

    std::cout << "\nShutting down...\n";
    gateway.stop();
    std::cout << "Gateway stopped\n";

    return 0;
}
