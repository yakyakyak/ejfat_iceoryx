/**
 * @file e2e_common.cpp
 * @brief Implementation of common E2E test utilities
 */

#include "e2e_common.hpp"
#include <fstream>
#include <sstream>
#include <chrono>
#include <thread>
#include <sys/stat.h>
#include <cstring>

namespace e2e {

// CRC64 table for ECMA polynomial
static uint64_t crc64_table[256];
static bool crc64_table_initialized = false;

static void init_crc64_table() {
    if (crc64_table_initialized) return;

    const uint64_t poly = 0xC96C5795D7870F42ULL; // ECMA-182 polynomial
    for (uint64_t i = 0; i < 256; i++) {
        uint64_t crc = i;
        for (int j = 0; j < 8; j++) {
            if (crc & 1) {
                crc = (crc >> 1) ^ poly;
            } else {
                crc >>= 1;
            }
        }
        crc64_table[i] = crc;
    }
    crc64_table_initialized = true;
}

uint64_t crc64(const uint8_t* data, size_t size) {
    init_crc64_table();
    uint64_t crc = 0xFFFFFFFFFFFFFFFFULL;
    for (size_t i = 0; i < size; i++) {
        crc = crc64_table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    }
    return crc ^ 0xFFFFFFFFFFFFFFFFULL;
}

void fillPattern(void* buffer, size_t size, uint64_t sequence, PatternType pattern) {
    auto* header = static_cast<E2EPayloadHeader*>(buffer);
    auto* data = static_cast<uint8_t*>(buffer);

    // Fill header
    header->magic = PAYLOAD_MAGIC;
    header->sequence = sequence;
    header->patternType = static_cast<uint32_t>(pattern);
    header->payloadSize = static_cast<uint32_t>(size);
    header->timestamp_ns = std::chrono::steady_clock::now().time_since_epoch().count();

    // Fill data portion based on pattern type
    size_t dataOffset = sizeof(E2EPayloadHeader);
    size_t dataSize = size - dataOffset;

    switch (pattern) {
        case PatternType::Sequential:
            // Each byte is (sequence * 256 + offset) & 0xFF
            for (size_t i = 0; i < dataSize; i++) {
                data[dataOffset + i] = static_cast<uint8_t>((sequence * 256 + i) & 0xFF);
            }
            break;

        case PatternType::Checksum: {
            // Fill with sequential pattern, then add CRC64 at the end
            size_t checksumOffset = size - 8;
            for (size_t i = dataOffset; i < checksumOffset; i++) {
                data[i] = static_cast<uint8_t>((sequence * 256 + i) & 0xFF);
            }
            // Calculate and store checksum
            uint64_t checksum = crc64(data, checksumOffset);
            std::memcpy(data + checksumOffset, &checksum, 8);
            break;
        }

        case PatternType::Stress:
            // Alternating 0x55/0xAA for bit-flip detection
            for (size_t i = 0; i < dataSize; i++) {
                data[dataOffset + i] = ((i + sequence) & 1) ? 0xAA : 0x55;
            }
            break;
    }
}

VerifyResult verifyPayload(const void* buffer, size_t size, uint64_t expectedSequence) {
    VerifyResult result;
    result.success = false;
    result.firstErrorOffset = 0;
    result.expectedValue = 0;
    result.actualValue = 0;

    const auto* header = static_cast<const E2EPayloadHeader*>(buffer);
    const auto* data = static_cast<const uint8_t*>(buffer);

    // Check magic number
    if (header->magic != PAYLOAD_MAGIC) {
        result.errorMessage = "Invalid magic number";
        result.firstErrorOffset = 0;
        result.expectedValue = static_cast<uint8_t>(PAYLOAD_MAGIC & 0xFF);
        result.actualValue = static_cast<uint8_t>(header->magic & 0xFF);
        return result;
    }

    // Check sequence
    if (header->sequence != expectedSequence) {
        result.errorMessage = "Sequence mismatch: expected " +
                             std::to_string(expectedSequence) +
                             " got " + std::to_string(header->sequence);
        return result;
    }

    // Check size
    if (header->payloadSize != size) {
        result.errorMessage = "Size mismatch: expected " +
                             std::to_string(size) +
                             " got " + std::to_string(header->payloadSize);
        return result;
    }

    // Verify data pattern
    PatternType pattern = static_cast<PatternType>(header->patternType);
    size_t dataOffset = sizeof(E2EPayloadHeader);
    size_t dataSize = size - dataOffset;

    switch (pattern) {
        case PatternType::Sequential:
            for (size_t i = 0; i < dataSize; i++) {
                uint8_t expected = static_cast<uint8_t>((expectedSequence * 256 + i) & 0xFF);
                if (data[dataOffset + i] != expected) {
                    result.errorMessage = "Data mismatch at offset " + std::to_string(dataOffset + i);
                    result.firstErrorOffset = dataOffset + i;
                    result.expectedValue = expected;
                    result.actualValue = data[dataOffset + i];
                    return result;
                }
            }
            break;

        case PatternType::Checksum: {
            // Verify checksum
            size_t checksumOffset = size - 8;
            uint64_t storedChecksum;
            std::memcpy(&storedChecksum, data + checksumOffset, 8);
            uint64_t calculatedChecksum = crc64(data, checksumOffset);
            if (storedChecksum != calculatedChecksum) {
                result.errorMessage = "Checksum mismatch";
                return result;
            }
            // Also verify sequential data
            for (size_t i = dataOffset; i < checksumOffset; i++) {
                uint8_t expected = static_cast<uint8_t>((expectedSequence * 256 + i) & 0xFF);
                if (data[i] != expected) {
                    result.errorMessage = "Data mismatch at offset " + std::to_string(i);
                    result.firstErrorOffset = i;
                    result.expectedValue = expected;
                    result.actualValue = data[i];
                    return result;
                }
            }
            break;
        }

        case PatternType::Stress:
            for (size_t i = 0; i < dataSize; i++) {
                uint8_t expected = ((i + expectedSequence) & 1) ? 0xAA : 0x55;
                if (data[dataOffset + i] != expected) {
                    result.errorMessage = "Stress pattern mismatch at offset " + std::to_string(dataOffset + i);
                    result.firstErrorOffset = dataOffset + i;
                    result.expectedValue = expected;
                    result.actualValue = data[dataOffset + i];
                    return result;
                }
            }
            break;
    }

    result.success = true;
    return result;
}

bool writeParams(const TestParams& params, const std::string& filepath) {
    std::ofstream out(filepath);
    if (!out) return false;

    out << "messageSize=" << params.messageSize << "\n";
    out << "messageCount=" << params.messageCount << "\n";
    out << "pattern=" << static_cast<uint32_t>(params.pattern) << "\n";
    out << "testName=" << params.testName << "\n";
    out << "receiverCount=" << params.receiverCount << "\n";

    return out.good();
}

bool readParams(const std::string& filepath, TestParams& params) {
    std::ifstream in(filepath);
    if (!in) return false;

    std::string line;
    while (std::getline(in, line)) {
        size_t pos = line.find('=');
        if (pos == std::string::npos) continue;

        std::string key = line.substr(0, pos);
        std::string value = line.substr(pos + 1);

        if (key == "messageSize") {
            params.messageSize = std::stoull(value);
        } else if (key == "messageCount") {
            params.messageCount = std::stoull(value);
        } else if (key == "pattern") {
            params.pattern = static_cast<PatternType>(std::stoul(value));
        } else if (key == "testName") {
            params.testName = value;
        } else if (key == "receiverCount") {
            params.receiverCount = std::stoull(value);
        }
    }

    return true;
}

bool writeSenderResults(const SenderResults& results, const std::string& filepath) {
    std::ofstream out(filepath);
    if (!out) return false;

    out << "sent=" << results.messagesSent << "\n";
    out << "bytes=" << results.totalBytes << "\n";
    out << "duration=" << results.durationSeconds << "\n";

    return out.good();
}

bool readSenderResults(const std::string& filepath, SenderResults& results) {
    std::ifstream in(filepath);
    if (!in) return false;

    std::string line;
    while (std::getline(in, line)) {
        size_t pos = line.find('=');
        if (pos == std::string::npos) continue;

        std::string key = line.substr(0, pos);
        std::string value = line.substr(pos + 1);

        if (key == "sent") {
            results.messagesSent = std::stoull(value);
        } else if (key == "bytes") {
            results.totalBytes = std::stoull(value);
        } else if (key == "duration") {
            results.durationSeconds = std::stod(value);
        }
    }

    return true;
}

bool writeReceiverResults(const ReceiverResults& results, const std::string& filepath) {
    std::ofstream out(filepath);
    if (!out) return false;

    out << "received=" << results.messagesReceived << "\n";
    out << "verified=" << results.messagesVerified << "\n";
    out << "failed=" << results.messagesFailed << "\n";
    out << "bytes=" << results.totalBytes << "\n";
    out << "duration=" << results.durationSeconds << "\n";
    out << "firstError=" << results.firstError << "\n";

    // Write failed sequences
    out << "failedSequences=";
    for (size_t i = 0; i < results.failedSequences.size(); i++) {
        if (i > 0) out << ",";
        out << results.failedSequences[i];
    }
    out << "\n";

    return out.good();
}

bool readReceiverResults(const std::string& filepath, ReceiverResults& results) {
    std::ifstream in(filepath);
    if (!in) return false;

    std::string line;
    while (std::getline(in, line)) {
        size_t pos = line.find('=');
        if (pos == std::string::npos) continue;

        std::string key = line.substr(0, pos);
        std::string value = line.substr(pos + 1);

        if (key == "received") {
            results.messagesReceived = std::stoull(value);
        } else if (key == "verified") {
            results.messagesVerified = std::stoull(value);
        } else if (key == "failed") {
            results.messagesFailed = std::stoull(value);
        } else if (key == "bytes") {
            results.totalBytes = std::stoull(value);
        } else if (key == "duration") {
            results.durationSeconds = std::stod(value);
        } else if (key == "firstError") {
            results.firstError = value;
        } else if (key == "failedSequences") {
            // Parse comma-separated list
            if (!value.empty()) {
                std::istringstream iss(value);
                std::string token;
                while (std::getline(iss, token, ',')) {
                    results.failedSequences.push_back(std::stoull(token));
                }
            }
        }
    }

    return true;
}

bool touchFile(const std::string& filepath) {
    std::ofstream out(filepath);
    return out.good();
}

bool waitForFile(const std::string& filepath, int timeoutSeconds) {
    auto startTime = std::chrono::steady_clock::now();
    auto timeout = std::chrono::seconds(timeoutSeconds);

    while (true) {
        struct stat buffer;
        if (stat(filepath.c_str(), &buffer) == 0) {
            return true;
        }

        auto elapsed = std::chrono::steady_clock::now() - startTime;
        if (elapsed > timeout) {
            return false;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}

} // namespace e2e
