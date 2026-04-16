#pragma once
#include <cstdint>

// Shared struct for pid2 → pid3 communication
struct XYZABData {
    float x;
    float y;
    float z;
    float a;
    float b;
    uint32_t seq;
    uint64_t timestamp_us;
};

namespace Topics {
    static constexpr uint32_t XYZAB_DATA = 102;
}
