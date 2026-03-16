#include "ejfat_iceoryx/gateway/BidirectionalGateway.hpp"
#include <iostream>

namespace ejfat_iceoryx {

BidirectionalGateway::BidirectionalGateway(const Config& config)
    : inbound_(std::make_unique<E2sarToIceoryxGateway>(config.inboundConfig)),
      outbound_(std::make_unique<IceoryxToE2sarGateway>(config.outboundConfig)) {
}

BidirectionalGateway::~BidirectionalGateway() {
    stop();
}

bool BidirectionalGateway::registerWorker(const std::string& nodeName) {
    return inbound_->registerWorker(nodeName);
}

bool BidirectionalGateway::start() {
    // Start inbound first (receiver)
    if (!inbound_->start()) {
        std::cerr << "Failed to start inbound gateway\n";
        return false;
    }

    // Then start outbound (sender)
    if (!outbound_->start()) {
        std::cerr << "Failed to start outbound gateway\n";
        inbound_->stop();  // Clean up inbound
        return false;
    }

    return true;
}

void BidirectionalGateway::stop() {
    // Stop in reverse order
    if (outbound_) {
        outbound_->stop();
    }
    if (inbound_) {
        inbound_->stop();
    }
}

bool BidirectionalGateway::isRunning() const {
    return inbound_->isRunning() && outbound_->isRunning();
}

const GatewayMetrics& BidirectionalGateway::getInboundMetrics() const {
    return inbound_->getMetrics();
}

const GatewayMetrics& BidirectionalGateway::getOutboundMetrics() const {
    return outbound_->getMetrics();
}

} // namespace ejfat_iceoryx
