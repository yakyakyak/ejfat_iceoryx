#ifndef EJFAT_ICEORYX_GATEWAY_CONFIG_HPP
#define EJFAT_ICEORYX_GATEWAY_CONFIG_HPP

#include "ServiceDescription.hpp"
#include <string>
#include <vector>
#include <optional>
#include <yaml-cpp/yaml.h>

// Forward declarations for E2SAR types
namespace e2sar {
    class EjfatURI;
    namespace DataPlane {
        class Segmenter;
        class Reassembler;
    }
}

namespace ejfat_iceoryx {

/**
 * @brief Configuration for gateways loaded from YAML files.
 */
class GatewayConfig {
public:
    struct E2SARSegmenterConfig {
        uint16_t dataId{0};
        uint32_t eventSrcId{1};
        bool useCP{true};
        uint16_t mtu{9000};
        uint16_t syncPeriodMs{1000};
        size_t numSendSockets{4};
        int sndSocketBufSize{8388608};  // 8 MB
        float rateGbps{-1.0};           // Unlimited

        static E2SARSegmenterConfig fromYaml(const YAML::Node& node);
    };

    struct E2SARReassemblerConfig {
        std::string dataIp;             // Empty = auto-detect
        uint16_t startingPort{19522};
        size_t numRecvThreads{4};
        bool useCP{true};
        bool withLBHeader{false};       // true for back-to-back testing
        int eventTimeoutMs{500};
        int rcvSocketBufSize{8388608};  // 8 MB

        static E2SARReassemblerConfig fromYaml(const YAML::Node& node);
    };

    struct IceoryxConfig {
        std::string runtimeName{"ejfat_gateway"};
        std::vector<ServiceDescription> subscriptions;
        ServiceDescription publication;

        static IceoryxConfig fromYaml(const YAML::Node& node);
    };

    struct WorkerConfig {
        std::string name{"worker-01"};
        float weight{1.0};

        static WorkerConfig fromYaml(const YAML::Node& node);
    };

    enum class Mode {
        IoxToE2sar,
        E2sarToIox,
        Bidirectional
    };

    // Main configuration fields
    std::string gatewayName{"ejfat_iceoryx_gateway"};
    std::string logLevel{"INFO"};
    std::string ejfatUri;
    E2SARSegmenterConfig segmenterConfig;
    E2SARReassemblerConfig reassemblerConfig;
    IceoryxConfig iceoryxConfig;
    WorkerConfig workerConfig;
    Mode mode{Mode::Bidirectional};

    /**
     * @brief Load configuration from YAML file.
     * @param filename Path to YAML configuration file
     * @return GatewayConfig or error message
     */
    static std::optional<GatewayConfig> loadFromFile(const std::string& filename);

    /**
     * @brief Load configuration from YAML node.
     * @param node YAML node containing configuration
     * @return GatewayConfig or error message
     */
    static std::optional<GatewayConfig> loadFromYaml(const YAML::Node& node);

private:
    static Mode parseModeString(const std::string& modeStr);
};

} // namespace ejfat_iceoryx

#endif // EJFAT_ICEORYX_GATEWAY_CONFIG_HPP
