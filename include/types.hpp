// #pragma once

// #include <cstdint>
// #include <string>
// #include <variant>
// #include <chrono>

// namespace flash {

// // ─── Primitive topic value types ─────────────────────────────────────────────
// using TopicValue = std::variant<std::string, double, int64_t>;

// enum class TopicValueType : uint8_t {
//     String = 0,
//     Double = 1,
//     Int    = 2
// };

// // ─── Transport scope ──────────────────────────────────────────────────────────
// enum class Scope : uint8_t {
//     LocalIPC         = 0,  ///< Shared mem between processes on same host (global)
//     LocalProcess     = 1,  ///< Shared mem, specific process pair (mmap, named)
//     NetworkGlobal    = 2,  ///< TCP/IP broadcast to all network peers
//     NetworkProcess   = 3   ///< TCP/IP unicast to a specific remote process
// };

// // ─── Message priority ─────────────────────────────────────────────────────────
// enum class Priority : uint8_t {
//     Low    = 0,
//     Normal = 1,
//     High   = 2,
//     RealTime = 3
// };

// // ─── A single published message ───────────────────────────────────────────────
// struct Message {
//     std::string              topic;
//     TopicValue               value;
//     Priority                 priority  = Priority::Normal;
//     std::chrono::nanoseconds timestamp = {};
//     uint64_t                 seq       = 0;
// };

// // ─── Route definition for one topic ──────────────────────────────────────────
// struct TopicRoute {
//     std::string topic;
//     Scope       scope;
//     Priority    priority       = Priority::Normal;
//     std::string remote_host    = {};  ///< Only used for NetworkProcess
//     uint16_t    remote_port    = 0;   ///< Only used for network scopes
// };

// } // namespace flash


#pragma once
#include <cstdint>
#include <variant>
#include <array>
#include <string>
#include <chrono>

enum class TopicValueType : uint8_t
{
    Int    = 0,
    IntArr = 1,   
    Double = 2,
    DblArr = 3,  
    Char   = 4,
    String = 5,
};

enum class Priority : uint8_t { Low = 0, Normal = 1, High = 2 };

struct IntArray17  { int64_t data[17]; };
struct DoubleArray10 { double data[10]; };

using TopicValue = std::variant<
    int64_t,          // Int
    IntArray17,       // IntArr
    double,           // Double
    DoubleArray10,    // DblArr
    char,             // Char
    std::string       // String
>;

struct Message
{
    std::string                      topic;
    TopicValue                       value;
    Priority                         priority  = Priority::Normal;
    std::chrono::nanoseconds         timestamp = {};
    uint64_t                         seq       = 0;
};


enum types
{
    tcp,
    udp,
    icp,
    tcpTo, // to a specific process
    udpTo,
    ipcTo
};
