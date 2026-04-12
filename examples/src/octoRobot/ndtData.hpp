#ifndef NDTDATA_HPP
#define NDTDATA_HPP

#include <string>
#include <chrono>
#include <array>

using TimePoint = std::chrono::steady_clock::time_point;

// Gate
struct Gate
{
    double Start{0.0};
    double Threshold{0.0};
    double End{0.0};
};

struct NDTData
{
    TimePoint timestamp;

    std::array<double, 2> Gain;      
    std::array<Gate, 2> Gates;       

    std::array<double, 3500> ascan;  
};

#endif // NDTDATA_HPP