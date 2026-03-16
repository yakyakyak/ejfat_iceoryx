#ifndef EJFAT_ICEORYX_GATEWAY_METRICS_HPP
#define EJFAT_ICEORYX_GATEWAY_METRICS_HPP

#include <cstdint>
#include <chrono>
#include <string>
#include <atomic>

namespace ejfat_iceoryx {

/**
 * @brief Gateway metrics for monitoring message flow and performance.
 *
 * Thread-safe metrics collection using atomic counters.
 */
class GatewayMetrics {
public:
    GatewayMetrics();

    /**
     * @brief Record a message received.
     * @param bytes Size of the message in bytes
     */
    void recordReceived(uint64_t bytes);

    /**
     * @brief Record a message forwarded.
     * @param bytes Size of the message in bytes
     */
    void recordForwarded(uint64_t bytes);

    /**
     * @brief Record a dropped message.
     */
    void recordDropped();

    /**
     * @brief Record an error.
     * @param errorMsg Error message to store
     */
    void recordError(const std::string& errorMsg);

    /**
     * @brief Update last message timestamp.
     */
    void updateLastMessageTime();

    // Getters (thread-safe)
    uint64_t getMessagesReceived() const;
    uint64_t getMessagesForwarded() const;
    uint64_t getMessagesDropped() const;
    uint64_t getBytesReceived() const;
    uint64_t getBytesForwarded() const;
    uint64_t getErrorCount() const;
    std::string getLastError() const;

    /**
     * @brief Get messages per second rate.
     * @return Rate in messages/second
     */
    double getMessagesPerSecond() const;

    /**
     * @brief Get bytes per second rate.
     * @return Rate in bytes/second
     */
    double getBytesPerSecond() const;

    /**
     * @brief Get drop rate (dropped / received).
     * @return Drop rate as fraction (0.0 to 1.0)
     */
    double getDropRate() const;

    /**
     * @brief Reset all metrics.
     */
    void reset();

private:
    std::atomic<uint64_t> messagesReceived_{0};
    std::atomic<uint64_t> messagesForwarded_{0};
    std::atomic<uint64_t> messagesDropped_{0};
    std::atomic<uint64_t> bytesReceived_{0};
    std::atomic<uint64_t> bytesForwarded_{0};
    std::atomic<uint64_t> errorCount_{0};

    std::chrono::steady_clock::time_point startTime_;
    std::atomic<std::chrono::steady_clock::rep> lastMessageTime_;

    std::string lastError_;
    mutable std::mutex errorMutex_;
};

} // namespace ejfat_iceoryx

#endif // EJFAT_ICEORYX_GATEWAY_METRICS_HPP
