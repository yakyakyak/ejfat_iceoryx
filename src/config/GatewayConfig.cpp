#include "ejfat_iceoryx/config/GatewayConfig.hpp"
#include <fstream>
#include <iostream>

namespace ejfat_iceoryx {

// E2SARSegmenterConfig
GatewayConfig::E2SARSegmenterConfig GatewayConfig::E2SARSegmenterConfig::fromYaml(const YAML::Node& node) {
    E2SARSegmenterConfig config;
    if (node["data_id"]) config.dataId = node["data_id"].as<uint16_t>();
    if (node["event_src_id"]) config.eventSrcId = node["event_src_id"].as<uint32_t>();
    if (node["use_cp"]) config.useCP = node["use_cp"].as<bool>();
    if (node["mtu"]) config.mtu = node["mtu"].as<uint16_t>();
    if (node["sync_period_ms"]) config.syncPeriodMs = node["sync_period_ms"].as<uint16_t>();
    if (node["num_send_sockets"]) config.numSendSockets = node["num_send_sockets"].as<size_t>();
    if (node["snd_socket_buf_size"]) config.sndSocketBufSize = node["snd_socket_buf_size"].as<int>();
    if (node["rate_gbps"]) config.rateGbps = node["rate_gbps"].as<float>();
    return config;
}

// E2SARReassemblerConfig
GatewayConfig::E2SARReassemblerConfig GatewayConfig::E2SARReassemblerConfig::fromYaml(const YAML::Node& node) {
    E2SARReassemblerConfig config;
    if (node["data_ip"]) config.dataIp = node["data_ip"].as<std::string>();
    if (node["starting_port"]) config.startingPort = node["starting_port"].as<uint16_t>();
    if (node["num_recv_threads"]) config.numRecvThreads = node["num_recv_threads"].as<size_t>();
    if (node["use_cp"]) config.useCP = node["use_cp"].as<bool>();
    if (node["with_lb_header"]) config.withLBHeader = node["with_lb_header"].as<bool>();
    if (node["event_timeout_ms"]) config.eventTimeoutMs = node["event_timeout_ms"].as<int>();
    if (node["rcv_socket_buf_size"]) config.rcvSocketBufSize = node["rcv_socket_buf_size"].as<int>();
    return config;
}

// IceoryxConfig
GatewayConfig::IceoryxConfig GatewayConfig::IceoryxConfig::fromYaml(const YAML::Node& node) {
    IceoryxConfig config;
    if (node["runtime_name"]) {
        config.runtimeName = node["runtime_name"].as<std::string>();
    }

    if (node["subscriptions"]) {
        for (const auto& sub : node["subscriptions"]) {
            config.subscriptions.push_back(ServiceDescription::fromYaml(sub));
        }
    }

    if (node["publication"]) {
        config.publication = ServiceDescription::fromYaml(node["publication"]);
    }

    return config;
}

// WorkerConfig
GatewayConfig::WorkerConfig GatewayConfig::WorkerConfig::fromYaml(const YAML::Node& node) {
    WorkerConfig config;
    if (node["name"]) config.name = node["name"].as<std::string>();
    if (node["weight"]) config.weight = node["weight"].as<float>();
    return config;
}

// Mode parsing
GatewayConfig::Mode GatewayConfig::parseModeString(const std::string& modeStr) {
    if (modeStr == "iox_to_e2sar") return Mode::IoxToE2sar;
    if (modeStr == "e2sar_to_iox") return Mode::E2sarToIox;
    if (modeStr == "bidirectional") return Mode::Bidirectional;
    throw std::runtime_error("Invalid mode: " + modeStr);
}

// Load from file
std::optional<GatewayConfig> GatewayConfig::loadFromFile(const std::string& filename) {
    try {
        YAML::Node root = YAML::LoadFile(filename);
        return loadFromYaml(root);
    } catch (const std::exception& e) {
        std::cerr << "Failed to load config from " << filename << ": " << e.what() << "\n";
        return std::nullopt;
    }
}

// Load from YAML node
std::optional<GatewayConfig> GatewayConfig::loadFromYaml(const YAML::Node& root) {
    try {
        GatewayConfig config;

        // Gateway settings
        if (root["gateway"]) {
            if (root["gateway"]["name"]) {
                config.gatewayName = root["gateway"]["name"].as<std::string>();
            }
            if (root["gateway"]["log_level"]) {
                config.logLevel = root["gateway"]["log_level"].as<std::string>();
            }
        }

        // E2SAR URI (required)
        if (!root["e2sar"] || !root["e2sar"]["uri"]) {
            throw std::runtime_error("Missing required field: e2sar.uri");
        }
        config.ejfatUri = root["e2sar"]["uri"].as<std::string>();

        // E2SAR Segmenter config
        if (root["e2sar"]["segmenter"]) {
            config.segmenterConfig = E2SARSegmenterConfig::fromYaml(root["e2sar"]["segmenter"]);
        }

        // E2SAR Reassembler config
        if (root["e2sar"]["reassembler"]) {
            config.reassemblerConfig = E2SARReassemblerConfig::fromYaml(root["e2sar"]["reassembler"]);
        }

        // iceoryx config (required)
        if (!root["iceoryx"]) {
            throw std::runtime_error("Missing required field: iceoryx");
        }
        config.iceoryxConfig = IceoryxConfig::fromYaml(root["iceoryx"]);

        // Worker config
        if (root["worker"]) {
            config.workerConfig = WorkerConfig::fromYaml(root["worker"]);
        }

        // Mode
        if (root["mode"] && root["mode"]["type"]) {
            config.mode = parseModeString(root["mode"]["type"].as<std::string>());
        }

        return config;
    } catch (const std::exception& e) {
        std::cerr << "Failed to parse YAML config: " << e.what() << "\n";
        return std::nullopt;
    }
}

} // namespace ejfat_iceoryx
