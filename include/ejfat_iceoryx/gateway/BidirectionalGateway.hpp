#ifndef EJFAT_ICEORYX_BIDIRECTIONAL_GATEWAY_HPP
#define EJFAT_ICEORYX_BIDIRECTIONAL_GATEWAY_HPP

#include "IceoryxToE2sarGateway.hpp"
#include "E2sarToIceoryxGateway.hpp"
#include <memory>

namespace ejfat_iceoryx {

/**
 * @brief Bidirectional gateway for user processing loop pattern.
 *
 * Receives from E2SAR, publishes to iceoryx for processing,
 * subscribes to processed data, sends back via E2SAR.
 */
class BidirectionalGateway {
public:
    struct Config {
        E2sarToIceoryxGateway::Config inboundConfig;
        IceoryxToE2sarGateway::Config outboundConfig;
    };

    /**
     * @brief Construct bidirectional gateway.
     * @param config Configuration for both directions
     */
    explicit BidirectionalGateway(const Config& config);

    /**
     * @brief Destructor - ensures clean shutdown.
     */
    ~BidirectionalGateway();

    // Non-copyable
    BidirectionalGateway(const BidirectionalGateway&) = delete;
    BidirectionalGateway& operator=(const BidirectionalGateway&) = delete;

    /**
     * @brief Register inbound worker with EJFAT control plane.
     * @param nodeName Worker node name
     * @return true on success, false on failure
     */
    bool registerWorker(const std::string& nodeName);

    /**
     * @brief Start both gateways.
     * @return true on success, false on failure
     */
    bool start();

    /**
     * @brief Stop both gateways.
     */
    void stop();

    /**
     * @brief Check if both gateways are running.
     * @return true if both running, false otherwise
     */
    bool isRunning() const;

    /**
     * @brief Get inbound gateway metrics.
     */
    const GatewayMetrics& getInboundMetrics() const;

    /**
     * @brief Get outbound gateway metrics.
     */
    const GatewayMetrics& getOutboundMetrics() const;

private:
    std::unique_ptr<E2sarToIceoryxGateway> inbound_;
    std::unique_ptr<IceoryxToE2sarGateway> outbound_;
};

} // namespace ejfat_iceoryx

#endif // EJFAT_ICEORYX_BIDIRECTIONAL_GATEWAY_HPP
