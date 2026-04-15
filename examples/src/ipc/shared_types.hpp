#pragma once

#include <cstdint>
#include <chrono>
#include <array>

// ─────────────────────────────────────────────────────────────────
//  shared_types.hpp
//
//  Include this in BOTH publisher and subscriber.
//  Never add virtual functions, std::string, or pointers here —
//  they are not safe to share across processes via raw memcpy.
//  Use only POD types, fixed-size arrays, and trivially-copyable types.
// ─────────────────────────────────────────────────────────────────

// ── Topics ────────────────────────────────────────────────────────
//  Define all topic IDs here so both sides always agree
namespace Topics
{
    constexpr uint32_t SENSOR_DATA = 100;
    constexpr uint32_t STATUS = 101;
}

// ── SensorData ────────────────────────────────────────────────────
struct SensorData
{
    uint64_t timestamp_us{0};        // microseconds since epoch
    uint32_t sensor_id{0};           // which sensor
    uint32_t seq{0};                 // sequence number
    float temperature{0.0f};         // °C
    float pressure{0.0f};            // hPa
    float humidity{0.0f};            // %RH
    std::array<float, 8> channels{}; // 8 raw ADC channels
    float temperature2{0.0f};        // °C
    float pressure2{0.0f};           // hPa
    float humidity2{0.0f};
};

// ── StatusMsg ─────────────────────────────────────────────────────
struct StatusMsg
{
    uint32_t node_id{0};
    uint32_t uptime_s{0}; // seconds since start
    bool healthy{true};
    uint8_t _pad[3]{}; // keep struct aligned
};

// ── Helper: get current time in microseconds ──────────────────────
inline uint64_t now_us()
{
    using namespace std::chrono;
    return duration_cast<microseconds>(
               steady_clock::now().time_since_epoch())
        .count();
}