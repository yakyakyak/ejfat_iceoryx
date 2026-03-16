#include "ejfat_iceoryx/metrics/GatewayMetrics.hpp"
#include <mutex>

namespace ejfat_iceoryx {

GatewayMetrics::GatewayMetrics()
    : startTime_(std::chrono::steady_clock::now()),
      lastMessageTime_(std::chrono::steady_clock::now().time_since_epoch().count()) {
}

void GatewayMetrics::recordReceived(uint64_t bytes) {
    messagesReceived_.fetch_add(1, std::memory_order_relaxed);
    bytesReceived_.fetch_add(bytes, std::memory_order_relaxed);
    updateLastMessageTime();
}

void GatewayMetrics::recordForwarded(uint64_t bytes) {
    messagesForwarded_.fetch_add(1, std::memory_order_relaxed);
    bytesForwarded_.fetch_add(bytes, std::memory_order_relaxed);
}

void GatewayMetrics::recordDropped() {
    messagesDropped_.fetch_add(1, std::memory_order_relaxed);
}

void GatewayMetrics::recordError(const std::string& errorMsg) {
    errorCount_.fetch_add(1, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lock(errorMutex_);
    lastError_ = errorMsg;
}

void GatewayMetrics::updateLastMessageTime() {
    auto now = std::chrono::steady_clock::now().time_since_epoch().count();
    lastMessageTime_.store(now, std::memory_order_relaxed);
}

uint64_t GatewayMetrics::getMessagesReceived() const {
    return messagesReceived_.load(std::memory_order_relaxed);
}

uint64_t GatewayMetrics::getMessagesForwarded() const {
    return messagesForwarded_.load(std::memory_order_relaxed);
}

uint64_t GatewayMetrics::getMessagesDropped() const {
    return messagesDropped_.load(std::memory_order_relaxed);
}

uint64_t GatewayMetrics::getBytesReceived() const {
    return bytesReceived_.load(std::memory_order_relaxed);
}

uint64_t GatewayMetrics::getBytesForwarded() const {
    return bytesForwarded_.load(std::memory_order_relaxed);
}

uint64_t GatewayMetrics::getErrorCount() const {
    return errorCount_.load(std::memory_order_relaxed);
}

std::string GatewayMetrics::getLastError() const {
    std::lock_guard<std::mutex> lock(errorMutex_);
    return lastError_;
}

double GatewayMetrics::getMessagesPerSecond() const {
    auto now = std::chrono::steady_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(now - startTime_).count();
    if (duration == 0) return 0.0;
    return (getMessagesForwarded() * 1000.0) / duration;
}

double GatewayMetrics::getBytesPerSecond() const {
    auto now = std::chrono::steady_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(now - startTime_).count();
    if (duration == 0) return 0.0;
    return (getBytesForwarded() * 1000.0) / duration;
}

double GatewayMetrics::getDropRate() const {
    uint64_t received = getMessagesReceived();
    if (received == 0) return 0.0;
    return static_cast<double>(getMessagesDropped()) / received;
}

void GatewayMetrics::reset() {
    messagesReceived_.store(0, std::memory_order_relaxed);
    messagesForwarded_.store(0, std::memory_order_relaxed);
    messagesDropped_.store(0, std::memory_order_relaxed);
    bytesReceived_.store(0, std::memory_order_relaxed);
    bytesForwarded_.store(0, std::memory_order_relaxed);
    errorCount_.store(0, std::memory_order_relaxed);
    startTime_ = std::chrono::steady_clock::now();
    lastMessageTime_.store(startTime_.time_since_epoch().count(), std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(errorMutex_);
        lastError_.clear();
    }
}

} // namespace ejfat_iceoryx
