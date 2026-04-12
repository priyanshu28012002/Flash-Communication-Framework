#ifndef IMUDATA_HPP
#define IMUDATA_HPP
#include <string>
#include <chrono>
using TimePoint = std::chrono::steady_clock::time_point;


struct Vec3
{
    double x{0.0};
    double y{0.0};
    double z{0.0};
};


struct Orientation
{
    double roll{0.0};
    double pitch{0.0};
    double yaw{0.0};
};


struct IMUData
{
    TimePoint timestamp;

    Vec3 accel;      
    Vec3 gyro;       
    Vec3 mag;        
    Orientation orientation;

    double temperature{0.0}; 
};
#endif // IMUDATA_HPP