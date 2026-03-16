#ifndef EJFAT_ICEORYX_E2SAR_TO_ICEORYX_GATEWAY_HPP
#define EJFAT_ICEORYX_E2SAR_TO_ICEORYX_GATEWAY_HPP

#include "ejfat_iceoryx/config/ServiceDescription.hpp"
#include "ejfat_iceoryx/metrics/GatewayMetrics.hpp"
#include <memory>
#include <string>
#include <chrono>

namespace ejfat_iceoryx {

/**
 * @brief Gateway that receives from E2SAR Reassembler and publishes to iceoryx.
 *
 * Uses UntypedPublisher for raw byte forwarding.
 */
class E2sarToIceoryxGateway {
public:
    struct Config {
        // E2SAR settings
        std::string ejfatUri;
        std::string dataIp;                     // Empty = auto-detect
        uint16_t startingPort{19522};
        size_t numRecvThreads{4};

        // E2SAR Reassembler flags
        bool useCP{true};
        bool withLBHeader{false};               // true for back-to-back testing
        int eventTimeoutMs{500};
        int rcvSocketBufSize{8388608};

        // iceoryx settings
        std::string runtimeName{"E2sarToIoxGateway"};
        ServiceDescription publication;
        size_t historyCapacity{10};

        // Threading
        std::chrono::milliseconds recvTimeout{100};
        bool blockOnPublish{false};
    };

    /**
     * @brief Construct gateway with configuration.
     * @param config Gateway configuration
     */
    explicit E2sarToIceoryxGateway(const Config& config);

    /**
     * @brief Destructor - ensures clean shutdown.
     */
    ~E2sarToIceoryxGateway();

    // Non-copyable
    E2sarToIceoryxGateway(const E2sarToIceoryxGateway&) = delete;
    E2sarToIceoryxGateway& operator=(const E2sarToIceoryxGateway&) = delete;

    /**
     * @brief Register worker with EJFAT control plane.
     * @param nodeName Worker node name
     * @return true on success, false on failure
     */
    bool registerWorker(const std::string& nodeName);

    /**
     * @brief Start the gateway (spawns worker threads, opens UDP ports).
     * @return true on success, false on failure
     */
    bool start();

    /**
     * @brief Stop the gateway (stops threads, closes sockets).
     */
    void stop();

    /**
     * @brief Check if gateway is running.
     * @return true if running, false otherwise
     */
    bool isRunning() const;

    /**
     * @brief Get current gateway metrics.
     * @return const reference to GatewayMetrics
     */
    const GatewayMetrics& getMetrics() const;

private:
    struct Impl;
    std::unique_ptr<Impl> pImpl_;
};

} // namespace ejfat_iceoryx

#endif // EJFAT_ICEORYX_E2SAR_TO_ICEORYX_GATEWAY_HPP
