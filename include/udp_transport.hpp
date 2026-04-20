// #pragma once

// #include "transport.hpp"
// #include <string>
// #include <atomic>

// namespace commframe {

// struct UdpConfig {
//     std::string bind_addr    { "0.0.0.0"         };
//     uint16_t    bind_port    { 9001               };
//     std::string target_addr  { "255.255.255.255"  };  
//     uint16_t    target_port  { 9001               };
//     bool        enable_bcast { true               };  
//     std::string mcast_group  { ""                 };  
//     std::string iface        { ""                 }; 
//     int         ttl          { 1                  };
//     int         recv_buf_size{ 2 * 1024 * 1024    };
// };


// class UdpTransport : public ITransport {
// public:
//     explicit UdpTransport(UdpConfig cfg);
//     ~UdpTransport() override;

//     Error open()  override;
//     Error close() override;
//     Error send(const Message& msg) override;
//     Error poll(MessageCallback cb, int timeout_ms = 0) override;
//     bool  is_open()  const override;
//     const char* name()  const override { return "udp"; }
//     TransportKind kind() const override { return TransportKind::UDP; }

//     /// Send to an explicit target (overrides config target_addr/port)
//     Error send_to(const std::string& addr, uint16_t port, const Message& msg);

// private:
//     UdpConfig         cfg_;
//     int               sock_fd_ { -1    };
//     std::atomic<bool> open_    { false };

//     Error join_multicast();
// };

// } // namespace commframe


#pragma once

#include "transport.hpp"
#include <string>
#include <atomic>
#include <mutex>
#include <thread>
#include <vector>
#include <functional>
#include <netinet/in.h>

namespace commframe {

struct UDPConfig {
    std::string multicast_group{};  // e.g., "239.0.0.1" - empty for unicast
    uint16_t port{9000};
    std::string bind_address{"0.0.0.0"};  // Address to bind to (receiver)
    bool is_creator{true};                 // true = sender, false = receiver
    bool multicast_loopback{true};         // Enable local loopback for multicast
    int ttl{1};                            // Time-to-live for multicast packets
    size_t buffer_size{65536};             // Socket receive buffer size
    int reconnect_retry_ms{1000};          // Retry interval for reconnection
    std::string node_name{"UDP"};
    int node_id{0};
};

class UDPTransport : public ITransport {
public:
    explicit UDPTransport(UDPConfig cfg);
    ~UDPTransport() override;

    const char* name() const override { return "udp"; }
    TransportKind kind() const override { return TransportKind::UDP; }

    Error open() override;
    Error close() override;
    Error send(const Message& msg) override;
    Error poll(MessageCallback cb, int timeout_ms) override;
    bool is_open() const override;
    bool is_creator() override { return cfg_.is_creator; }
    bool is_active() override { return is_active_; }
    std::string channel() override { 
        return cfg_.multicast_group.empty() ? 
               "udp:" + std::to_string(cfg_.port) : 
               "udp:" + cfg_.multicast_group + ":" + std::to_string(cfg_.port);
    }
    bool try_reconnect() override;

private:
    Error setup_socket();
    Error setup_multicast();
    Error send_unicast(const Message& msg);
    Error send_multicast(const Message& msg);
    
    UDPConfig cfg_;
    int sock_fd_{-1};
    std::atomic<bool> open_{false};
    std::atomic<bool> is_active_{false};
    
    struct sockaddr_in send_addr_;
    struct sockaddr_in bind_addr_;
    
    mutable std::mutex reconnect_mtx_;
    std::vector<uint8_t> recv_buffer_;
};

} // namespace commframe