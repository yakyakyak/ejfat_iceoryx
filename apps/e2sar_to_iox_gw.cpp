/**
 * @file e2sar_to_iox_gw.cpp
 * @brief Standalone E2SAR to iceoryx gateway application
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

    std::cout << "E2SAR -> iceoryx Gateway\n";
    std::cout << "Loading config from: " << argv[1] << "\n";

    // Load configuration
    auto configOpt = ejfat_iceoryx::GatewayConfig::loadFromFile(argv[1]);
    if (!configOpt) {
        std::cerr << "Failed to load configuration\n";
        return 1;
    }

    auto& config = *configOpt;

    // Create gateway config
    ejfat_iceoryx::E2sarToIceoryxGateway::Config gwConfig;
    gwConfig.ejfatUri = config.ejfatUri;
    gwConfig.dataIp = config.reassemblerConfig.dataIp;
    gwConfig.startingPort = config.reassemblerConfig.startingPort;
    gwConfig.numRecvThreads = config.reassemblerConfig.numRecvThreads;
    gwConfig.useCP = config.reassemblerConfig.useCP;
    gwConfig.withLBHeader = config.reassemblerConfig.withLBHeader;
    gwConfig.eventTimeoutMs = config.reassemblerConfig.eventTimeoutMs;
    gwConfig.rcvSocketBufSize = config.reassemblerConfig.rcvSocketBufSize;
    gwConfig.runtimeName = config.iceoryxConfig.runtimeName;
    gwConfig.publication = config.iceoryxConfig.publication;

    // Create gateway
    ejfat_iceoryx::E2sarToIceoryxGateway gateway(gwConfig);

    // Register worker if using control plane
    if (gwConfig.useCP) {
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
    std::cout << "Listening on ports: " << gwConfig.startingPort
              << "-" << (gwConfig.startingPort + gwConfig.numRecvThreads - 1) << "\n";
    std::cout << "Publishing to: " << gwConfig.publication.toString() << "\n";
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
