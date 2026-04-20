#pragma once

#include <cstdint>
#include <string>
#include <functional>
#include <vector>
#include <memory>
#include <chrono>
#include <optional>

namespace commframe {

// ─────────────────────────────────────────────
//  Transport Kind
// ─────────────────────────────────────────────
enum class TransportKind : uint8_t {
    MMAP   = 0x01,   ///< Shared memory IPC (same host)
    TCP    = 0x02,   ///< TCP – reliable, ordered, unicast
    UDP    = 0x03,   ///< UDP – broadcast / multicast
    SERIAL = 0x04,   ///< TTY serial (/dev/ttyUSB0, /dev/ttyS0 …)
};

// ─────────────────────────────────────────────
//  Message Priority
// ─────────────────────────────────────────────
enum class Priority : uint8_t {
    LOW    = 0,
    NORMAL = 1,
    HIGH   = 2,
    URGENT = 3,
};

// ─────────────────────────────────────────────
//  Error codes
// ─────────────────────────────────────────────
enum class Error : int32_t {
    OK             =  0,
    NOT_CONNECTED  = -1,
    TIMEOUT        = -2,
    BUFFER_FULL    = -3,
    INVALID_ARG    = -4,
    PERMISSION     = -5,
    IO_ERROR       = -6,
    INVALID_CONFIG = -7,
    UNKNOWN        = -99,
};

inline const char* error_str(Error e) {
    switch (e) {
        case Error::OK:            return "OK";
        case Error::NOT_CONNECTED: return "Not connected";
        case Error::TIMEOUT:       return "Timeout";
        case Error::BUFFER_FULL:   return "Buffer full";
        case Error::INVALID_ARG:   return "Invalid argument";
        case Error::PERMISSION:    return "Permission denied";
        case Error::IO_ERROR:      return "I/O error";
        case Error::INVALID_CONFIG:    return "config error";
        default:                   return "Unknown error";
    }
}

// ─────────────────────────────────────────────
//  Byte buffer alias
// ─────────────────────────────────────────────
using Bytes    = std::vector<uint8_t>;
using NodeId   = uint32_t;
using TopicId  = uint32_t;

// ─────────────────────────────────────────────
//  Connection options (generic)
// ─────────────────────────────────────────────
struct ConnectOptions {
    std::chrono::milliseconds connect_timeout { 5000 };
    std::chrono::milliseconds recv_timeout    { 1000 };
    bool                      auto_reconnect  { true  };
    uint32_t                  max_retries     { 5     };
};

} // namespace commframe
