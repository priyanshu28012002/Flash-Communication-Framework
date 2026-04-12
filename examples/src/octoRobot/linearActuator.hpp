#ifndef LinearActuator
#define LinearActuator

#include <string>
#include <chrono>
#include <array>

using TimePoint = std::chrono::steady_clock::time_point;



struct LinearActuator
{
    TimePoint timestamp;

   double left;
   double right;
};

#endif // LinearActuator