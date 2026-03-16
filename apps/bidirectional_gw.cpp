/**
 * @file bidirectional_gw.cpp
 * @brief Standalone bidirectional gateway application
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

    std::cout << "Bidirectional Gateway (E2SAR <-> iceoryx <-> E2SAR)\n";
    std::cout << "Loading config from: " << argv[1] << "\n";

    // Load configuration
    auto configOpt = ejfat_iceoryx::GatewayConfig::loadFromFile(argv[1]);
    if (!configOpt) {
        std::cerr << "Failed to load configuration\n";
        return 1;
    }

    auto& config = *configOpt;

    // Create bidirectional config
    ejfat_iceoryx::BidirectionalGateway::Config gwConfig;

    // Inbound (E2SAR -> iceoryx)
    gwConfig.inboundConfig.ejfatUri = config.ejfatUri;
    gwConfig.inboundConfig.dataIp = config.reassemblerConfig.dataIp;
    gwConfig.inboundConfig.startingPort = config.reassemblerConfig.startingPort;
    gwConfig.inboundConfig.numRecvThreads = config.reassemblerConfig.numRecvThreads;
    gwConfig.inboundConfig.useCP = config.reassemblerConfig.useCP;
    gwConfig.inboundConfig.withLBHeader = config.reassemblerConfig.withLBHeader;
    gwConfig.inboundConfig.eventTimeoutMs = config.reassemblerConfig.eventTimeoutMs;
    gwConfig.inboundConfig.rcvSocketBufSize = config.reassemblerConfig.rcvSocketBufSize;
    gwConfig.inboundConfig.runtimeName = config.iceoryxConfig.runtimeName;
    gwConfig.inboundConfig.publication = config.iceoryxConfig.publication;

    // Outbound (iceoryx -> E2SAR)
    gwConfig.outboundConfig.ejfatUri = config.ejfatUri;
    gwConfig.outboundConfig.dataId = config.segmenterConfig.dataId;
    gwConfig.outboundConfig.eventSrcId = config.segmenterConfig.eventSrcId;
    gwConfig.outboundConfig.useCP = config.segmenterConfig.useCP;
    gwConfig.outboundConfig.mtu = config.segmenterConfig.mtu;
    gwConfig.outboundConfig.syncPeriodMs = config.segmenterConfig.syncPeriodMs;
    gwConfig.outboundConfig.numSendSockets = config.segmenterConfig.numSendSockets;
    gwConfig.outboundConfig.sndSocketBufSize = config.segmenterConfig.sndSocketBufSize;
    gwConfig.outboundConfig.rateGbps = config.segmenterConfig.rateGbps;
    gwConfig.outboundConfig.runtimeName = config.iceoryxConfig.runtimeName;
    gwConfig.outboundConfig.subscriptions = config.iceoryxConfig.subscriptions;

    // Create gateway
    ejfat_iceoryx::BidirectionalGateway gateway(gwConfig);

    // Register worker if using control plane
    if (gwConfig.inboundConfig.useCP) {
        std::cout << "Registering worker: " << config.workerConfig.name << "\n";
        if (!gateway.registerWorker(config.workerConfig.name)) {
            std::cerr << "Failed to register worker\n";
            return 1;
        }
    }

    // Start gateway
    if (!gateway.start()) {
        std::cerr << "Failed to start gateway\n";
        return 1;
    }

    std::cout << "Gateway started successfully\n";
    std::cout << "Inbound: Receiving on ports " << gwConfig.inboundConfig.startingPort
              << "-" << (gwConfig.inboundConfig.startingPort + gwConfig.inboundConfig.numRecvThreads - 1)
              << ", publishing to " << gwConfig.inboundConfig.publication.toString() << "\n";
    std::cout << "Outbound: Subscribing to:\n";
    for (const auto& sub : gwConfig.outboundConfig.subscriptions) {
        std::cout << "  - " << sub.toString() << "\n";
    }
    std::cout << "Press Ctrl+C to stop\n\n";

    // Main monitoring loop
    auto lastPrint = std::chrono::steady_clock::now();
    while (g_running && gateway.isRunning()) {
        std::this_thread::sleep_for(std::chrono::seconds(1));

        auto now = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - lastPrint).count();

        if (elapsed >= 5) {
            auto inMetrics = gateway.getInboundMetrics();
            auto outMetrics = gateway.getOutboundMetrics();

            std::cout << "Inbound:  "
                      << "Recv=" << inMetrics.getMessagesReceived()
                      << " Fwd=" << inMetrics.getMessagesForwarded()
                      << " Rate=" << static_cast<int>(inMetrics.getMessagesPerSecond()) << " msg/s\n";
            std::cout << "Outbound: "
                      << "Recv=" << outMetrics.getMessagesReceived()
                      << " Fwd=" << outMetrics.getMessagesForwarded()
                      << " Rate=" << static_cast<int>(outMetrics.getMessagesPerSecond()) << " msg/s\n";
            std::cout << std::endl;

            lastPrint = now;
        }
    }

    std::cout << "\nShutting down...\n";
    gateway.stop();
    std::cout << "Gateway stopped\n";

    return 0;
}
