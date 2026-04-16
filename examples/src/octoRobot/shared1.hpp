#pragma once
#include <cstdint>

// Shared struct for pid1 → pid2 communication
struct XYZData
{
    float x;
    float y;
    float z;
};

struct X
{
    float x;
};

struct Y
{
    float y;
};
struct Z
{
    float z;
};
namespace Topics
{
    static constexpr uint32_t X = 101;
    static constexpr uint32_t Y = 102;

    static constexpr uint32_t Z = 103;
    static constexpr uint32_t XYZ_DATA = 104;

}
