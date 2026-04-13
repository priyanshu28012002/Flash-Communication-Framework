#pragma once

#include <cstdint>
#include <chrono>
#include <array>

struct JoyData
{
    uint16_t button;
    std::array<int, 8> asix;
};
