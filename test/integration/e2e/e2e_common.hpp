/**
 * @file e2e_common.hpp
 * @brief Common utilities for end-to-end data integrity tests
 */

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace e2e {

// Magic number for payload identification
constexpr uint64_t PAYLOAD_MAGIC = 0xE2E2E2E2E2E2E2E2ULL;

// Pattern types
enum class PatternType : uint32_t {
    Sequential = 1,  // Unique sequential pattern per message
    Checksum = 2,    // Data with CRC64 checksum
    Stress = 3       // Alternating 0x55/0xAA pattern
};

// Payload header structure (32 bytes)
struct E2EPayloadHeader {
    uint64_t magic;          // Must be PAYLOAD_MAGIC
    uint64_t sequence;       // Message sequence number
    uint32_t patternType;    // PatternType enum value
    uint32_t payloadSize;    // Total size including header
    uint64_t timestamp_ns;   // Send time for latency measurement
} __attribute__((packed));

static_assert(sizeof(E2EPayloadHeader) == 32, "Header must be 32 bytes");

// Verification result
struct VerifyResult {
    bool success;
    size_t firstErrorOffset;  // Offset of first mismatch (if any)
    uint8_t expectedValue;    // Expected value at error offset
    uint8_t actualValue;      // Actual value at error offset
    std::string errorMessage;
};

// Sender results
struct SenderResults {
    size_t messagesSent;
    size_t totalBytes;
    double durationSeconds;
};

// Receiver results
struct ReceiverResults {
    size_t messagesReceived;
    size_t messagesVerified;
    size_t messagesFailed;
    size_t totalBytes;
    double durationSeconds;
    std::vector<size_t> failedSequences;
    std::string firstError;
};

// Test parameters
struct TestParams {
    size_t messageSize;
    size_t messageCount;
    PatternType pattern;
    std::string testName;
    size_t receiverCount{1};  // Number of receivers to wait for (default: 1)
};

/**
 * Fill buffer with test pattern
 * @param buffer Output buffer (must be at least size bytes)
 * @param size Total size including header
 * @param sequence Message sequence number
 * @param pattern Pattern type to generate
 */
void fillPattern(void* buffer, size_t size, uint64_t sequence, PatternType pattern);

/**
 * Verify payload against expected pattern
 * @param buffer Input buffer containing payload
 * @param size Expected size
 * @param expectedSequence Expected sequence number
 * @return Verification result with details of any mismatch
 */
VerifyResult verifyPayload(const void* buffer, size_t size, uint64_t expectedSequence);

/**
 * Write test parameters to file
 * @param params Parameters to write
 * @param filepath Output file path
 * @return true on success
 */
bool writeParams(const TestParams& params, const std::string& filepath);

/**
 * Read test parameters from file
 * @param filepath Input file path
 * @param params Output parameters
 * @return true on success
 */
bool readParams(const std::string& filepath, TestParams& params);

/**
 * Write sender results to file
 * @param results Results to write
 * @param filepath Output file path
 * @return true on success
 */
bool writeSenderResults(const SenderResults& results, const std::string& filepath);

/**
 * Read sender results from file
 * @param filepath Input file path
 * @param results Output results
 * @return true on success
 */
bool readSenderResults(const std::string& filepath, SenderResults& results);

/**
 * Write receiver results to file
 * @param results Results to write
 * @param filepath Output file path
 * @return true on success
 */
bool writeReceiverResults(const ReceiverResults& results, const std::string& filepath);

/**
 * Read receiver results from file
 * @param filepath Input file path
 * @param results Output results
 * @return true on success
 */
bool readReceiverResults(const std::string& filepath, ReceiverResults& results);

/**
 * Create a file to signal readiness
 * @param filepath File to create
 * @return true on success
 */
bool touchFile(const std::string& filepath);

/**
 * Wait for file to exist (with timeout)
 * @param filepath File to wait for
 * @param timeoutSeconds Maximum time to wait
 * @return true if file exists, false on timeout
 */
bool waitForFile(const std::string& filepath, int timeoutSeconds = 30);

/**
 * Calculate CRC64 checksum
 * @param data Input data
 * @param size Data size
 * @return 64-bit checksum
 */
uint64_t crc64(const uint8_t* data, size_t size);

} // namespace e2e
