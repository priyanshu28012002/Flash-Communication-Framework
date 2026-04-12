#ifndef LIDARDATA_HPP
#define LIDARDATA_HPP

#include <vector>
#include <chrono>

using TimePoint = std::chrono::steady_clock::time_point;

struct LidarPoint
{
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};

    float intensity{0.0f};  
    float timeOffset{0.0f}; 
};


struct LidarFrame
{
    TimePoint timestamp;

    std::vector<LidarPoint> points;

    
    uint32_t width{0};   
    uint32_t height{0};

    bool isDense{true};
};

#endif // LIDARDATA_HPP