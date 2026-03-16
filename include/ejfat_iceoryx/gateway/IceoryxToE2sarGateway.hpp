#ifndef EJFAT_ICEORYX_ICEORYX_TO_E2SAR_GATEWAY_HPP
#define EJFAT_ICEORYX_ICEORYX_TO_E2SAR_GATEWAY_HPP

#include "ejfat_iceoryx/config/ServiceDescription.hpp"
#include "ejfat_iceoryx/metrics/GatewayMetrics.hpp"
#include <memory>
#include <string>
#include <vector>
#include <chrono>

namespace ejfat_iceoryx {

/**
 * @brief Gateway that subscribes to iceoryx topics and forwards to E2SAR Segmenter.
 *
 * Supports multiple service descriptions with a single Segmenter.
 * Uses WaitSet for efficient event-driven reception from iceoryx.
 */
class IceoryxToE2sarGateway {
public:
    struct Config {
        // E2SAR settings
        std::string ejfatUri;
        uint16_t dataId{0};
        uint32_t eventSrcId{1};

        // E2SAR Segmenter flags
        bool useCP{true};
        uint16_t mtu{9000};
        uint16_t syncPeriodMs{1000};
        size_t numSendSockets{4};
        int sndSocketBufSize{8388608};
        float rateGbps{-1.0};

        // iceoryx settings
        std::string runtimeName{"IoxToE2sarGateway"};
        std::vector<ServiceDescription> subscriptions;

        // Threading
        size_t queueCapacity{256};
        bool useWaitSet{true};
        std::chrono::milliseconds pollTimeout{10};
    };

    /**
     * @brief Construct gateway with configuration.
     * @param config Gateway configuration
     */
    explicit IceoryxToE2sarGateway(const Config& config);

    /**
     * @brief Destructor - ensures clean shutdown.
     */
    ~IceoryxToE2sarGateway();

    // Non-copyable
    IceoryxToE2sarGateway(const IceoryxToE2sarGateway&) = delete;
    IceoryxToE2sarGateway& operator=(const IceoryxToE2sarGateway&) = delete;

    /**
     * @brief Start the gateway (spawns worker threads, opens sockets).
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
     * @brief Add a new subscription dynamically.
     * @param service Service description to subscribe to
     * @return true on success, false on failure
     */
    bool addSubscription(const ServiceDescription& service);

    /**
     * @brief Remove a subscription.
     * @param service Service description to unsubscribe from
     * @return true on success, false on failure
     */
    bool removeSubscription(const ServiceDescription& service);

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

#endif // EJFAT_ICEORYX_ICEORYX_TO_E2SAR_GATEWAY_HPP
